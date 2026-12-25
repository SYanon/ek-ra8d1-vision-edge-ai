/*
 * nn.c - int8 inference engine, see nn.h
 *
 * The arithmetic of one output value, for every layer with weights:
 *
 *   acc    = bias + sum over the kernel of (input + in_offset) * weight      32 bit integer
 *   scaled = round(acc * multiplier / 2^31 * 2^shift)                        back to the 8 bit scale
 *   output = clamp(scaled + out_offset, act_min, act_max)
 *
 * Kernel positions that fall outside the image (padding) are skipped. The
 * rounding in the second line is the "double rounding" of the TensorFlow
 * Lite reference kernels (see requantize). With it the person detection
 * model gives the same value as TensorFlow Lite Micro in every element of
 * every layer, provided TensorFlow Lite Micro is compiled with
 * TFLITE_SINGLE_ROUNDING=0. Its newer default, single rounding, rounds once
 * and differs by a few counts in some elements (docs/07_verification.md).
 */
#include "nn/nn.h"

#include <stddef.h>

#if defined(__ARM_FEATURE_MVE) && (__ARM_FEATURE_MVE & 1)
 #include <arm_mve.h>
 #define NN_HAVE_HELIUM    (1)
#elif defined(HOST_MVE_EMULATION)
 #include "util/mve_emu.h"
 #define NN_HAVE_HELIUM    (1)
#else
 #define NN_HAVE_HELIUM    (0)
#endif

/* Keeps the compiler from vectorising the reference code on its own, so that "scalar" means scalar. */
#if defined(__GNUC__) && !defined(__clang__)
 #define NN_SCALAR    __attribute__((optimize("no-tree-vectorize")))
#else
 #define NN_SCALAR
#endif

/*******************************************************************************************************************
 * Shared arithmetic
 ******************************************************************************************************************/

/* acc * multiplier / 2^31 * 2^shift with the two rounding steps of TensorFlow Lite (double rounding):
 *   1. high = round(acc * multiplier / 2^31), a tie goes up (toward plus infinity)
 *   2. result = round(high / 2^-shift), a tie goes away from zero
 * The nudge in step 1 looks as if it rounded ties away from zero, but the division by 2^31 truncates and
 * that brings a negative tie back up: -1.5 becomes -1. multiplier is never negative here, so the one
 * overflow case of step 1 (both factors INT32_MIN) cannot occur. */
static inline int32_t requantize (int32_t acc, int32_t multiplier, int shift)
{
    int     left    = (shift > 0) ? shift : 0;
    int     right   = (shift > 0) ? 0 : -shift;
    int64_t product = (int64_t) (int32_t) ((uint32_t) acc << left) * (int64_t) multiplier;
    int64_t nudge   = (product >= 0) ? ((int64_t) 1 << 30) : (1 - ((int64_t) 1 << 30));
    int32_t high    = (int32_t) ((product + nudge) / ((int64_t) 1 << 31));

    if (right > 0)
    {
        int32_t mask      = (int32_t) ((1U << right) - 1U);
        int32_t remainder = high & mask;
        int32_t threshold = (mask >> 1) + ((high < 0) ? 1 : 0);

        high = (high >> right) + ((remainder > threshold) ? 1 : 0);
    }

    return high;
}

static inline int8_t finish (int32_t acc, const nn_layer_t * l, int channel)
{
    int32_t v = requantize(acc, l->multiplier[channel], l->shift[channel]) + l->out_offset;

    if (v < l->act_min)
    {
        v = l->act_min;
    }

    if (v > l->act_max)
    {
        v = l->act_max;
    }

    return (int8_t) v;
}

/* The kernel rows and columns that lie inside the image for one output position. */
typedef struct
{
    int y0;                            /* image row and column under kernel element (0, 0) */
    int x0;
    int ky0;                           /* first and one past the last valid kernel row     */
    int ky1;
    int kx0;
    int kx1;
} window_t;

static inline void window_rows (const nn_layer_t * l, int oy, window_t * w)
{
    w->y0  = (oy * l->stride_h) - l->pad_top;
    w->ky0 = (w->y0 < 0) ? -w->y0 : 0;
    w->ky1 = ((w->y0 + l->kernel_h) > l->in_h) ? (l->in_h - w->y0) : l->kernel_h;
}

static inline void window_columns (const nn_layer_t * l, int ox, window_t * w)
{
    w->x0  = (ox * l->stride_w) - l->pad_left;
    w->kx0 = (w->x0 < 0) ? -w->x0 : 0;
    w->kx1 = ((w->x0 + l->kernel_w) > l->in_w) ? (l->in_w - w->x0) : l->kernel_w;
}

/*******************************************************************************************************************
 * Scalar reference kernels
 ******************************************************************************************************************/

/* Convolution. Also runs 1x1 and dense layers: for those the kernel is 1x1 and nothing is ever padded. */
NN_SCALAR static void conv_scalar (const nn_layer_t * l, const int8_t * in, int8_t * out)
{
    const int32_t offset = l->in_offset;
    const int     in_c   = l->in_c;
    window_t      win;

    for (int oy = 0; oy < l->out_h; oy++)
    {
        window_rows(l, oy, &win);

        for (int ox = 0; ox < l->out_w; ox++)
        {
            window_columns(l, ox, &win);

            /* Values per kernel row that lie inside the image. They are neighbours in memory, both in the
             * image (row, column, channel order) and in the weights. */
            int n = (win.kx1 - win.kx0) * in_c;

            for (int oc = 0; oc < l->out_c; oc++)
            {
                int32_t acc = l->bias[oc];

                for (int ky = win.ky0; ky < win.ky1; ky++)
                {
                    const int8_t * p = &in[((((win.y0 + ky) * l->in_w) + win.x0 + win.kx0) * in_c)];
                    const int8_t * w = &l->weights[((((oc * l->kernel_h) + ky) * l->kernel_w) + win.kx0) * in_c];

                    for (int i = 0; i < n; i++)
                    {
                        acc += ((int32_t) p[i] + offset) * (int32_t) w[i];
                    }
                }

                *out++ = finish(acc, l, oc);
            }
        }
    }
}

NN_SCALAR static void depthwise_scalar (const nn_layer_t * l, const int8_t * in, int8_t * out)
{
    const int32_t offset   = l->in_offset;
    const int     channels = l->in_c;
    window_t      win;

    for (int oy = 0; oy < l->out_h; oy++)
    {
        window_rows(l, oy, &win);

        for (int ox = 0; ox < l->out_w; ox++)
        {
            window_columns(l, ox, &win);

            for (int c = 0; c < channels; c++)
            {
                int32_t acc = l->bias[c];

                for (int ky = win.ky0; ky < win.ky1; ky++)
                {
                    for (int kx = win.kx0; kx < win.kx1; kx++)
                    {
                        int32_t value  = in[((((win.y0 + ky) * l->in_w) + win.x0 + kx) * channels) + c];
                        int32_t weight = l->weights[((((ky * l->kernel_w) + kx)) * channels) + c];

                        acc += (value + offset) * weight;
                    }
                }

                *out++ = finish(acc, l, c);
            }
        }
    }
}

static void pool (const nn_layer_t * l, const int8_t * in, int8_t * out, bool average)
{
    const int channels = l->in_c;
    window_t  win;

    for (int oy = 0; oy < l->out_h; oy++)
    {
        window_rows(l, oy, &win);

        for (int ox = 0; ox < l->out_w; ox++)
        {
            window_columns(l, ox, &win);

            int count = (win.ky1 - win.ky0) * (win.kx1 - win.kx0);

            for (int c = 0; c < channels; c++)
            {
                int32_t sum  = 0;
                int32_t best = -128;

                for (int ky = win.ky0; ky < win.ky1; ky++)
                {
                    for (int kx = win.kx0; kx < win.kx1; kx++)
                    {
                        int32_t value = in[((((win.y0 + ky) * l->in_w) + win.x0 + kx) * channels) + c];

                        sum += value;
                        if (value > best)
                        {
                            best = value;
                        }
                    }
                }

                int32_t v = best;

                if (average && (count > 0))
                {
                    /* Round to nearest, ties away from zero (integer division truncates toward zero). */
                    v = (sum > 0) ? ((sum + (count / 2)) / count) : ((sum - (count / 2)) / count);
                }

                if (v < l->act_min)
                {
                    v = l->act_min;
                }

                if (v > l->act_max)
                {
                    v = l->act_max;
                }

                *out++ = (int8_t) v;
            }
        }
    }
}

/*******************************************************************************************************************
 * Helium kernels
 ******************************************************************************************************************/

#if NN_HAVE_HELIUM

/* Four accumulators at once through the requantisation, then four int8 results into memory.
 *
 *   VQRDMULH is step 1 of requantize() in one instruction: a saturating, rounding, doubling multiply that
 *   keeps the high half, floor((2 * a * b + 2^31) / 2^32). That is round(a * b / 2^31) with ties going up,
 *   exactly what step 1 computes.
 *   VRSHL with a negative count is a rounding shift right that also sends ties up. Step 2 wants ties away
 *   from zero, so negative values are lowered by one before the shift (the "fix" below). */
typedef struct
{
    const int32_t * multiplier;
    const int8_t  * shift;
    int32_t         out_offset;
    int32x4_t       low;
    int32x4_t       high;
} requant_t;

/* Copies what the requantisation needs out of the layer once per call of a kernel. Reading it again for
 * every output would cost time: the compiler cannot prove that writing results does not change the layer. */
static inline void requant_init (requant_t * q, const nn_layer_t * l)
{
    q->multiplier = l->multiplier;
    q->shift      = l->shift;
    q->out_offset = l->out_offset;
    q->low        = vdupq_n_s32(l->act_min);
    q->high       = vdupq_n_s32(l->act_max);
}

static inline void requantize_store_4 (const requant_t * q, int channel, int32x4_t acc, int8_t * out)
{
    int32x4_t multiplier = vld1q_s32(&q->multiplier[channel]);
    int32x4_t shift      = vldrbq_s32(&q->shift[channel]);          /* four int8 widened to int32 */
    int32x4_t zero       = vdupq_n_s32(0);
    int32x4_t left       = vmaxq_s32(shift, zero);
    int32x4_t right      = vminq_s32(shift, zero);                  /* zero or negative */

    acc = vqrdmulhq_s32(vshlq_s32(acc, left), multiplier);

    /* (acc AND right) has its sign bit set only if acc is negative and there is a right shift to do. */
    int32x4_t fix = vshrq_n_s32(vandq_s32(acc, right), 31);         /* -1 or 0 */

    acc = vrshlq_s32(vqaddq_s32(acc, fix), right);
    acc = vaddq_n_s32(acc, q->out_offset);
    acc = vmaxq_s32(acc, q->low);
    acc = vminq_s32(acc, q->high);

    vstrbq_s32(out, acc);                                           /* low byte of each lane */
}

/* General convolution. Each kernel row inside the image is one dot product over neighbouring bytes:
 * eight int8 values at a time are widened to 16 bit, the input offset is added, and VMLADAVA multiplies
 * the pairs and adds all eight products to a 32 bit sum. */
static void conv_helium (const nn_layer_t * l, const int8_t * in, int8_t * out)
{
    const int16_t offset = l->in_offset;
    const int     in_c   = l->in_c;
    window_t      win;

    for (int oy = 0; oy < l->out_h; oy++)
    {
        window_rows(l, oy, &win);

        for (int ox = 0; ox < l->out_w; ox++)
        {
            window_columns(l, ox, &win);

            int n = (win.kx1 - win.kx0) * in_c;

            for (int oc = 0; oc < l->out_c; oc++)
            {
                int32_t acc = l->bias[oc];

                for (int ky = win.ky0; ky < win.ky1; ky++)
                {
                    const int8_t * p     = &in[((((win.y0 + ky) * l->in_w) + win.x0 + win.kx0) * in_c)];
                    const int8_t * w     = &l->weights[((((oc * l->kernel_h) + ky) * l->kernel_w) + win.kx0) * in_c];
                    int32_t        count = n;

                    while (count > 0)
                    {
                        /* Tail predication: the last block loads only the lanes that exist. Lanes that are
                         * not loaded are zero in the weights, so they add nothing to the sum. */
                        mve_pred16_t active = vctp16q((uint32_t) count);
                        int16x8_t    a      = vaddq_n_s16(vldrbq_z_s16(p, active), offset);
                        int16x8_t    b      = vldrbq_z_s16(w, active);

                        acc    = vmladavaq_s16(acc, a, b);
                        p     += 8;
                        w     += 8;
                        count -= 8;
                    }
                }

                *out++ = finish(acc, l, oc);
            }
        }
    }
}

/* 1x1 convolution and dense layers: the bulk of the work in a MobileNet.
 *
 * Without padding the input offset can be folded into the bias once, offline (bias_folded, see
 * ml/nn_emit.py). What remains is a plain dot product of int8 values, which VMLADAVA does sixteen pairs at
 * a time. Four output channels share each load of the input vector, and their four sums go through the
 * requantisation together. */
static void pointwise_helium (const nn_layer_t * l, const int8_t * in, int8_t * out)
{
    const int       pixels = l->out_h * l->out_w;
    const int       n      = l->in_c;
    const int       out_c  = l->out_c;
    const int32_t * bias   = l->bias_folded;
    requant_t       q;

    requant_init(&q, l);

    for (int pixel = 0; pixel < pixels; pixel++)
    {
        const int8_t * w  = l->weights;
        int            oc = 0;

        for ( ; (oc + 4) <= out_c; oc += 4)
        {
            const int8_t * p     = in;
            const int8_t * w0    = w;
            const int8_t * w1    = w + n;
            const int8_t * w2    = w + (2 * n);
            const int8_t * w3    = w + (3 * n);
            int32_t        acc[4];
            int32_t        count = n;

            acc[0] = bias[oc];
            acc[1] = bias[oc + 1];
            acc[2] = bias[oc + 2];
            acc[3] = bias[oc + 3];

            while (count > 0)
            {
                mve_pred16_t active = vctp8q((uint32_t) count);
                int8x16_t    a      = vldrbq_z_s8(p, active);

                acc[0] = vmladavaq_s8(acc[0], a, vldrbq_z_s8(w0, active));
                acc[1] = vmladavaq_s8(acc[1], a, vldrbq_z_s8(w1, active));
                acc[2] = vmladavaq_s8(acc[2], a, vldrbq_z_s8(w2, active));
                acc[3] = vmladavaq_s8(acc[3], a, vldrbq_z_s8(w3, active));

                p     += 16;
                w0    += 16;
                w1    += 16;
                w2    += 16;
                w3    += 16;
                count -= 16;
            }

            requantize_store_4(&q, oc, vld1q_s32(acc), out);
            out += 4;
            w   += 4 * n;
        }

        /* Output channels left over when the count is not a multiple of four. */
        for ( ; oc < out_c; oc++)
        {
            const int8_t * p     = in;
            int32_t        sum   = bias[oc];
            int32_t        count = n;

            while (count > 0)
            {
                mve_pred16_t active = vctp8q((uint32_t) count);

                sum    = vmladavaq_s8(sum, vldrbq_z_s8(p, active), vldrbq_z_s8(w, active));
                p     += 16;
                w     += 16;
                count -= 16;
            }

            w     += count;            /* count is zero or negative here: step back to the end of the row */
            *out++ = finish(sum, l, oc);
        }

        in += n;
    }
}

/* Depthwise convolution: four channels at a time in 32 bit lanes. For every kernel element inside the image
 * four input bytes and four weight bytes are widened, multiplied and added to four running sums. */
static void depthwise_helium (const nn_layer_t * l, const int8_t * in, int8_t * out)
{
    const int32_t   offset   = l->in_offset;
    const int       channels = l->in_c;
    const int       in_w     = l->in_w;
    const int       kernel_w = l->kernel_w;
    const int8_t  * weights  = l->weights;
    const int32_t * bias     = l->bias;
    requant_t       q;
    window_t        win;

    requant_init(&q, l);

    for (int oy = 0; oy < l->out_h; oy++)
    {
        window_rows(l, oy, &win);

        for (int ox = 0; ox < l->out_w; ox++)
        {
            window_columns(l, ox, &win);

            int c = 0;

            for ( ; (c + 4) <= channels; c += 4)
            {
                int32x4_t acc = vld1q_s32(&bias[c]);

                for (int ky = win.ky0; ky < win.ky1; ky++)
                {
                    for (int kx = win.kx0; kx < win.kx1; kx++)
                    {
                        const int8_t * p = &in[((((win.y0 + ky) * in_w) + win.x0 + kx) * channels) + c];
                        const int8_t * w = &weights[(((ky * kernel_w) + kx) * channels) + c];

                        acc = vaddq_s32(acc, vmulq_s32(vaddq_n_s32(vldrbq_s32(p), offset), vldrbq_s32(w)));
                    }
                }

                requantize_store_4(&q, c, acc, out);
                out += 4;
            }

            for ( ; c < channels; c++)
            {
                int32_t acc = l->bias[c];

                for (int ky = win.ky0; ky < win.ky1; ky++)
                {
                    for (int kx = win.kx0; kx < win.kx1; kx++)
                    {
                        int32_t value  = in[((((win.y0 + ky) * l->in_w) + win.x0 + kx) * channels) + c];
                        int32_t weight = l->weights[(((ky * l->kernel_w) + kx) * channels) + c];

                        acc += (value + offset) * weight;
                    }
                }

                *out++ = finish(acc, l, c);
            }
        }
    }
}

#endif                                 /* NN_HAVE_HELIUM */

/*******************************************************************************************************************
 * Public functions
 ******************************************************************************************************************/

bool nn_helium_built (void)
{
    return 0 != NN_HAVE_HELIUM;
}

const char * nn_op_name (uint8_t op)
{
    static const char * const names[] = {"conv", "conv 1x1", "depthwise", "avg pool", "max pool", "dense"};

    return (op < (sizeof(names) / sizeof(names[0]))) ? names[op] : "?";
}

const int8_t * nn_run (const nn_model_t * model, const int8_t * input, int8_t * arena, nn_impl_t impl,
                       const nn_profile_t * profile)
{
    /* Two halves of the arena take turns: a layer reads one and writes the other. */
    int8_t       * half[2] = {arena, arena + (model->arena_bytes / 2U)};
    const int8_t * src     = input;
    int            turn    = 0;
    bool           helium  = (NN_IMPL_HELIUM == impl) && nn_helium_built();

#if !NN_HAVE_HELIUM
    (void) helium;
#endif

    for (int i = 0; i < model->layer_count; i++)
    {
        const nn_layer_t * l   = &model->layers[i];
        int8_t           * dst = half[turn];
        uint32_t           t0  = (NULL != profile) ? profile->clock_us() : 0U;

        switch (l->op)
        {
            case NN_OP_CONV:
            {
#if NN_HAVE_HELIUM
                if (helium)
                {
                    conv_helium(l, src, dst);
                    break;
                }
#endif
                conv_scalar(l, src, dst);
                break;
            }

            case NN_OP_CONV_1X1:
            case NN_OP_DENSE:
            {
#if NN_HAVE_HELIUM
                if (helium)
                {
                    pointwise_helium(l, src, dst);
                    break;
                }
#endif
                conv_scalar(l, src, dst);
                break;
            }

            case NN_OP_DEPTHWISE:
            {
#if NN_HAVE_HELIUM
                if (helium)
                {
                    depthwise_helium(l, src, dst);
                    break;
                }
#endif
                depthwise_scalar(l, src, dst);
                break;
            }

            case NN_OP_AVG_POOL:
            {
                pool(l, src, dst, true);
                break;
            }

            default:
            {
                pool(l, src, dst, false);
                break;
            }
        }

        if (NULL != profile)
        {
            profile->layer_us[i] = profile->clock_us() - t0;
        }

        src  = dst;
        turn = 1 - turn;
    }

    return src;
}

uint32_t nn_selftest (const nn_model_t * model, const int8_t * inputs, const int8_t * outputs, int tests,
                      int8_t * arena)
{
    uint32_t in_count = (uint32_t) model->in_h * model->in_w * model->in_c;
    uint32_t failed   = nn_helium_built() ? 0U : NN_SELFTEST_NO_HELIUM;

    for (int test = 0; test < tests; test++)
    {
        const int8_t * input  = &inputs[(uint32_t) test * in_count];
        const int8_t * expect = &outputs[(uint32_t) test * model->out_count];

        for (int impl = 0; impl < (nn_helium_built() ? 2 : 1); impl++)
        {
            const int8_t * result = nn_run(model, input, arena, (nn_impl_t) impl, NULL);

            for (uint32_t i = 0U; i < model->out_count; i++)
            {
                if (result[i] != expect[i])
                {
                    failed |= (0 == impl) ? NN_SELFTEST_SCALAR_WRONG : NN_SELFTEST_HELIUM_WRONG;
                }
            }
        }
    }

    return failed;
}

/* e^x for x <= 0 without the C maths library: e^x = (e^(x / 256))^256, and for the small argument four
 * terms of the power series are accurate to about seven digits. */
static float exp_negative (float x)
{
    if (x < -40.0f)
    {
        return 0.0f;
    }

    float t = x * (1.0f / 256.0f);
    float e = 1.0f + (t * (1.0f + (t * (0.5f + (t * ((1.0f / 6.0f) + (t * (1.0f / 24.0f))))))));

    for (int i = 0; i < 8; i++)
    {
        e *= e;
    }

    return e;
}

void nn_softmax (const nn_model_t * model, const int8_t * output, float * probabilities)
{
    int   top = -128;
    float sum = 0.0f;

    for (uint32_t i = 0U; i < model->out_count; i++)
    {
        if (output[i] > top)
        {
            top = output[i];
        }
    }

    /* Subtracting the largest value first keeps every exponent at or below zero. */
    for (uint32_t i = 0U; i < model->out_count; i++)
    {
        probabilities[i] = exp_negative((float) (output[i] - top) * model->out_scale);
        sum             += probabilities[i];
    }

    for (uint32_t i = 0U; i < model->out_count; i++)
    {
        probabilities[i] /= sum;
    }
}
