/*
 * filters.c - gray image kernels in scalar and Helium versions, see filters.h
 */
#include "vision/filters.h"

#include <stddef.h>

/* Which vector back end is available:
 *   target build            Helium instructions through <arm_mve.h>
 *   host build with -DHOST_MVE_EMULATION  the C models in util/mve_emu.h
 *   otherwise               no vector code, the *_helium names call the scalar code */
#if defined(__ARM_FEATURE_MVE) && (__ARM_FEATURE_MVE & 1)
 #include <arm_mve.h>
 #define VIS_HAVE_HELIUM    (1)
#elif defined(HOST_MVE_EMULATION)
 #include "util/mve_emu.h"
 #define VIS_HAVE_HELIUM    (1)
#else
 #define VIS_HAVE_HELIUM    (0)
#endif

/* GCC vectorises simple loops by itself at -O2. The baseline must stay scalar for the comparison to mean
 * anything, so the attribute switches that off for the reference functions. */
#if defined(__GNUC__) && !defined(__clang__)
 #define VIS_SCALAR    __attribute__((optimize("no-tree-vectorize")))
#else
 #define VIS_SCALAR
#endif

static vis_impl_t s_impl = VIS_IMPL_SCALAR;
static bool       s_selftest_passed;

/*******************************************************************************************************************
 * Scalar reference versions
 ******************************************************************************************************************/

VIS_SCALAR void vis_absdiff_scalar (const uint8_t * a, const uint8_t * b, uint8_t * dst, uint32_t n)
{
    for (uint32_t i = 0U; i < n; i++)
    {
        int d = (int) a[i] - (int) b[i];

        dst[i] = (uint8_t) ((d < 0) ? -d : d);
    }
}

VIS_SCALAR void vis_threshold_scalar (const uint8_t * src, uint8_t * dst, uint32_t n, uint8_t level)
{
    for (uint32_t i = 0U; i < n; i++)
    {
        dst[i] = (src[i] > level) ? 255U : 0U;
    }
}

VIS_SCALAR uint32_t vis_sum_scalar (const uint8_t * src, uint32_t n)
{
    uint32_t sum = 0U;

    for (uint32_t i = 0U; i < n; i++)
    {
        sum += src[i];
    }

    return sum;
}

VIS_SCALAR uint32_t vis_count_above_scalar (const uint8_t * src, uint32_t n, uint8_t level)
{
    uint32_t count = 0U;

    for (uint32_t i = 0U; i < n; i++)
    {
        if (src[i] > level)
        {
            count++;
        }
    }

    return count;
}

/* One Sobel output pixel. p points at the centre pixel, w is the row length.
 *
 *        gx kernel        gy kernel
 *        -1  0 +1         -1 -2 -1
 *        -2  0 +2          0  0  0
 *        -1  0 +1         +1 +2 +1                                                                              */
static inline uint8_t sobel_pixel (const uint8_t * p, int w)
{
    int a  = p[-w - 1];
    int b  = p[-w];
    int c  = p[-w + 1];
    int d  = p[-1];
    int f  = p[1];
    int g  = p[w - 1];
    int h  = p[w];
    int i  = p[w + 1];
    int gx = (c + (2 * f) + i) - (a + (2 * d) + g);
    int gy = (g + (2 * h) + i) - (a + (2 * b) + c);
    int m  = ((gx < 0) ? -gx : gx) + ((gy < 0) ? -gy : gy);

    return (uint8_t) ((m > 255) ? 255 : m);
}

/* Clears the one pixel frame around the image, where the 3 x 3 window does not fit. */
static void sobel_border (uint8_t * dst, int w, int h)
{
    for (int x = 0; x < w; x++)
    {
        dst[x]                = 0U;
        dst[((h - 1) * w) + x] = 0U;
    }

    for (int y = 0; y < h; y++)
    {
        dst[y * w]           = 0U;
        dst[(y * w) + w - 1] = 0U;
    }
}

VIS_SCALAR void vis_sobel_scalar (const uint8_t * src, uint8_t * dst, int w, int h)
{
    if ((w < 3) || (h < 3))
    {
        for (int i = 0; i < (w * h); i++)
        {
            dst[i] = 0U;
        }

        return;
    }

    sobel_border(dst, w, h);

    for (int y = 1; y < (h - 1); y++)
    {
        for (int x = 1; x < (w - 1); x++)
        {
            dst[(y * w) + x] = sobel_pixel(&src[(y * w) + x], w);
        }
    }
}

/*******************************************************************************************************************
 * Helium versions
 *
 * The 1-D kernels use tail predication: vctp8q(n) gives a mask with the first min(n, 16) lanes active, and
 * the predicated load, operation and store touch only those lanes. The last, partial block is therefore
 * handled by the same code as all others and no scalar clean-up loop is needed.
 ******************************************************************************************************************/

#if VIS_HAVE_HELIUM

void vis_absdiff_helium (const uint8_t * a, const uint8_t * b, uint8_t * dst, uint32_t n)
{
    while (n > 0U)
    {
        mve_pred16_t active = vctp8q(n);
        uint8x16_t   va     = vld1q_z_u8(a, active);
        uint8x16_t   vb     = vld1q_z_u8(b, active);

        vst1q_p_u8(dst, vabdq_x_u8(va, vb, active), active);

        a   += 16;
        b   += 16;
        dst += 16;
        n    = (n > 16U) ? (n - 16U) : 0U;
    }
}

void vis_threshold_helium (const uint8_t * src, uint8_t * dst, uint32_t n, uint8_t level)
{
    uint8x16_t white = vdupq_n_u8(255U);
    uint8x16_t black = vdupq_n_u8(0U);

    while (n > 0U)
    {
        mve_pred16_t active = vctp8q(n);
        uint8x16_t   v      = vld1q_z_u8(src, active);
        mve_pred16_t above  = vcmphiq_n_u8(v, level);

        vst1q_p_u8(dst, vpselq_u8(white, black, above), active);

        src += 16;
        dst += 16;
        n    = (n > 16U) ? (n - 16U) : 0U;
    }
}

uint32_t vis_sum_helium (const uint8_t * src, uint32_t n)
{
    uint32_t sum = 0U;

    while (n > 0U)
    {
        mve_pred16_t active = vctp8q(n);

        /* Adds the active lanes, widened to 32 bits, to the running sum in one instruction. */
        sum = vaddvaq_p_u8(sum, vld1q_z_u8(src, active), active);

        src += 16;
        n    = (n > 16U) ? (n - 16U) : 0U;
    }

    return sum;
}

uint32_t vis_count_above_helium (const uint8_t * src, uint32_t n, uint8_t level)
{
    uint32_t count = 0U;

    while (n > 0U)
    {
        mve_pred16_t active = vctp8q(n);
        mve_pred16_t above  = vcmphiq_m_n_u8(vld1q_z_u8(src, active), level, active);

        /* For 8 bit lanes a predicate has one bit per lane, so counting bits counts pixels. */
        count += (uint32_t) __builtin_popcount((unsigned) above);

        src += 16;
        n    = (n > 16U) ? (n - 16U) : 0U;
    }

    return count;
}

void vis_sobel_helium (const uint8_t * src, uint8_t * dst, int w, int h)
{
    if ((w < 3) || (h < 3))
    {
        vis_sobel_scalar(src, dst, w, h);

        return;
    }

    sobel_border(dst, w, h);

    uint16x8_t limit = vdupq_n_u16(255U);

    for (int y = 1; y < (h - 1); y++)
    {
        const uint8_t * r0  = &src[(y - 1) * w];
        const uint8_t * r1  = r0 + w;
        const uint8_t * r2  = r1 + w;
        uint8_t       * out = &dst[y * w];
        int             x   = 1;

        /* 8 pixels per step. Each load widens 8 bytes to 16 bit lanes, because the sums reach 4 * 255. */
        for ( ; (x + 8) <= (w - 1); x += 8)
        {
            uint16x8_t a = vldrbq_u16(&r0[x - 1]);
            uint16x8_t b = vldrbq_u16(&r0[x]);
            uint16x8_t c = vldrbq_u16(&r0[x + 1]);
            uint16x8_t d = vldrbq_u16(&r1[x - 1]);
            uint16x8_t f = vldrbq_u16(&r1[x + 1]);
            uint16x8_t g = vldrbq_u16(&r2[x - 1]);
            uint16x8_t k = vldrbq_u16(&r2[x]);
            uint16x8_t i = vldrbq_u16(&r2[x + 1]);

            uint16x8_t right  = vaddq_u16(vaddq_u16(c, i), vshlq_n_u16(f, 1));
            uint16x8_t left   = vaddq_u16(vaddq_u16(a, g), vshlq_n_u16(d, 1));
            uint16x8_t bottom = vaddq_u16(vaddq_u16(g, i), vshlq_n_u16(k, 1));
            uint16x8_t top    = vaddq_u16(vaddq_u16(a, c), vshlq_n_u16(b, 1));

            int16x8_t gx = vsubq_s16(vreinterpretq_s16_u16(right), vreinterpretq_s16_u16(left));
            int16x8_t gy = vsubq_s16(vreinterpretq_s16_u16(bottom), vreinterpretq_s16_u16(top));

            uint16x8_t mag = vaddq_u16(vreinterpretq_u16_s16(vabsq_s16(gx)), vreinterpretq_u16_s16(vabsq_s16(gy)));

            /* Limit to 255 and store the low byte of every lane. */
            vstrbq_u16(&out[x], vminq_u16(mag, limit));
        }

        /* The last few pixels of the row. */
        for ( ; x < (w - 1); x++)
        {
            out[x] = sobel_pixel(&src[(y * w) + x], w);
        }
    }
}

#else                                  /* no vector back end in this build */

void vis_absdiff_helium (const uint8_t * a, const uint8_t * b, uint8_t * dst, uint32_t n)
{
    vis_absdiff_scalar(a, b, dst, n);
}

void vis_threshold_helium (const uint8_t * src, uint8_t * dst, uint32_t n, uint8_t level)
{
    vis_threshold_scalar(src, dst, n, level);
}

uint32_t vis_sum_helium (const uint8_t * src, uint32_t n)
{
    return vis_sum_scalar(src, n);
}

uint32_t vis_count_above_helium (const uint8_t * src, uint32_t n, uint8_t level)
{
    return vis_count_above_scalar(src, n, level);
}

void vis_sobel_helium (const uint8_t * src, uint8_t * dst, int w, int h)
{
    vis_sobel_scalar(src, dst, w, h);
}

#endif

/*******************************************************************************************************************
 * Selection and self-test
 ******************************************************************************************************************/

bool vis_helium_built (void)
{
    return 0 != VIS_HAVE_HELIUM;
}

vis_impl_t vis_set_impl (vis_impl_t impl)
{
    s_impl = ((VIS_IMPL_HELIUM == impl) && s_selftest_passed) ? VIS_IMPL_HELIUM : VIS_IMPL_SCALAR;

    return s_impl;
}

vis_impl_t vis_get_impl (void)
{
    return s_impl;
}

#define SELFTEST_W       (37)          /* odd sizes on purpose: rows end inside a vector */
#define SELFTEST_H       (11)
#define SELFTEST_BYTES   (SELFTEST_W * SELFTEST_H)
#define SELFTEST_GUARD   (16)          /* bytes after each output that must stay untouched */

static bool same_bytes (const uint8_t * a, const uint8_t * b, uint32_t n)
{
    for (uint32_t i = 0U; i < n; i++)
    {
        if (a[i] != b[i])
        {
            return false;
        }
    }

    return true;
}

uint32_t vis_selftest (void)
{
    static uint8_t in_a[SELFTEST_BYTES];
    static uint8_t in_b[SELFTEST_BYTES];
    static uint8_t out_s[SELFTEST_BYTES + SELFTEST_GUARD];
    static uint8_t out_h[SELFTEST_BYTES + SELFTEST_GUARD];
    uint32_t       failed = 0U;
    uint32_t       seed   = 0x12345678U;

    if (!vis_helium_built())
    {
        s_selftest_passed = false;

        return VIS_KERNEL_NOT_BUILT;
    }

    /* Pseudo random pixels (xorshift), with the extreme values 0 and 255 well represented. */
    for (uint32_t i = 0U; i < SELFTEST_BYTES; i++)
    {
        seed   ^= seed << 13;
        seed   ^= seed >> 17;
        seed   ^= seed << 5;
        in_a[i] = (uint8_t) seed;
        in_b[i] = (uint8_t) (seed >> 8);
        if (0U == (seed & 0x70000U))
        {
            in_a[i] = (0U != (seed & 0x80000U)) ? 255U : 0U;
        }
    }

    /* Every length from 0 to 40 covers empty input, a partial block, exact blocks and blocks plus tail. */
    for (uint32_t n = 0U; n <= 40U; n++)
    {
        uint8_t level = (uint8_t) (n * 6U);

        for (uint32_t i = 0U; i < (n + SELFTEST_GUARD); i++)
        {
            out_s[i] = 0xA5U;
            out_h[i] = 0xA5U;
        }

        vis_absdiff_scalar(in_a, in_b, out_s, n);
        vis_absdiff_helium(in_a, in_b, out_h, n);
        if (!same_bytes(out_s, out_h, n + SELFTEST_GUARD))
        {
            failed |= VIS_KERNEL_ABSDIFF;
        }

        vis_threshold_scalar(in_a, out_s, n, level);
        vis_threshold_helium(in_a, out_h, n, level);
        if (!same_bytes(out_s, out_h, n + SELFTEST_GUARD))
        {
            failed |= VIS_KERNEL_THRESHOLD;
        }

        if (vis_sum_scalar(in_a, n) != vis_sum_helium(in_a, n))
        {
            failed |= VIS_KERNEL_SUM;
        }

        if (vis_count_above_scalar(in_a, n, level) != vis_count_above_helium(in_a, n, level))
        {
            failed |= VIS_KERNEL_COUNT;
        }
    }

    /* The whole buffer once more, and the 2-D kernel at several widths. */
    if (vis_sum_scalar(in_a, SELFTEST_BYTES) != vis_sum_helium(in_a, SELFTEST_BYTES))
    {
        failed |= VIS_KERNEL_SUM;
    }

    for (int w = 3; w <= SELFTEST_W; w++)
    {
        for (uint32_t i = 0U; i < (SELFTEST_BYTES + SELFTEST_GUARD); i++)
        {
            out_s[i] = 0xA5U;
            out_h[i] = 0xA5U;
        }

        vis_sobel_scalar(in_a, out_s, w, SELFTEST_H);
        vis_sobel_helium(in_a, out_h, w, SELFTEST_H);
        if (!same_bytes(out_s, out_h, SELFTEST_BYTES + SELFTEST_GUARD))
        {
            failed |= VIS_KERNEL_SOBEL;
        }
    }

    s_selftest_passed = (0U == failed);
    if (!s_selftest_passed)
    {
        s_impl = VIS_IMPL_SCALAR;
    }

    return failed;
}

/*******************************************************************************************************************
 * Dispatch
 ******************************************************************************************************************/

void vis_absdiff (const uint8_t * a, const uint8_t * b, uint8_t * dst, uint32_t n)
{
    if (VIS_IMPL_HELIUM == s_impl)
    {
        vis_absdiff_helium(a, b, dst, n);
    }
    else
    {
        vis_absdiff_scalar(a, b, dst, n);
    }
}

void vis_threshold (const uint8_t * src, uint8_t * dst, uint32_t n, uint8_t level)
{
    if (VIS_IMPL_HELIUM == s_impl)
    {
        vis_threshold_helium(src, dst, n, level);
    }
    else
    {
        vis_threshold_scalar(src, dst, n, level);
    }
}

uint32_t vis_sum (const uint8_t * src, uint32_t n)
{
    return (VIS_IMPL_HELIUM == s_impl) ? vis_sum_helium(src, n) : vis_sum_scalar(src, n);
}

uint32_t vis_count_above (const uint8_t * src, uint32_t n, uint8_t level)
{
    return (VIS_IMPL_HELIUM == s_impl) ? vis_count_above_helium(src, n, level) : vis_count_above_scalar(src, n,
                                                                                                         level);
}

void vis_sobel (const uint8_t * src, uint8_t * dst, int w, int h)
{
    if (VIS_IMPL_HELIUM == s_impl)
    {
        vis_sobel_helium(src, dst, w, h);
    }
    else
    {
        vis_sobel_scalar(src, dst, w, h);
    }
}

/*******************************************************************************************************************
 * Histogram based kernels (scalar only: a histogram update depends on the previous one)
 ******************************************************************************************************************/

void vis_histogram (const uint8_t * src, uint32_t n, uint32_t hist[256])
{
    for (int i = 0; i < 256; i++)
    {
        hist[i] = 0U;
    }

    for (uint32_t i = 0U; i < n; i++)
    {
        hist[src[i]]++;
    }
}

void vis_apply_lut (const uint8_t * src, uint8_t * dst, uint32_t n, const uint8_t lut[256])
{
    for (uint32_t i = 0U; i < n; i++)
    {
        dst[i] = lut[src[i]];
    }
}

void vis_equalize_lut (const uint32_t hist[256], uint32_t n, uint8_t lut[256])
{
    /* Classic histogram equalisation: map each level to the share of pixels at or below it. The darkest
     * level present maps to 0 so that the full range is used. */
    uint32_t cdf_min = 0U;
    uint32_t cdf     = 0U;

    for (int i = 0; i < 256; i++)
    {
        if (0U != hist[i])
        {
            cdf_min = hist[i];
            break;
        }
    }

    bool flat = (n <= cdf_min);        /* every pixel has the same level */

    for (int i = 0; i < 256; i++)
    {
        cdf += hist[i];

        if (flat)
        {
            lut[i] = (uint8_t) i;      /* nothing to spread out: leave the image alone */
        }
        else if (cdf < cdf_min)
        {
            lut[i] = 0U;               /* below the darkest level that occurs */
        }
        else
        {
            lut[i] = (uint8_t) ((((uint64_t) (cdf - cdf_min) * 255U) + ((n - cdf_min) / 2U)) / (n - cdf_min));
        }
    }
}

uint8_t vis_otsu_level (const uint32_t hist[256], uint32_t n)
{
    /* Otsu: choose the level that maximises the variance between the two classes,
     *   w0 * w1 * (mean0 - mean1)^2
     * computed with running sums so that one pass over the histogram is enough. */
    uint64_t total_sum = 0U;

    for (int i = 0; i < 256; i++)
    {
        total_sum += (uint64_t) i * hist[i];
    }

    uint64_t sum0  = 0U;
    uint32_t w0    = 0U;
    double   best  = -1.0;
    int      level = 127;

    for (int i = 0; i < 256; i++)
    {
        w0   += hist[i];
        sum0 += (uint64_t) i * hist[i];

        uint32_t w1 = n - w0;
        if ((0U == w0) || (0U == w1))
        {
            continue;
        }

        double mean0   = (double) sum0 / (double) w0;
        double mean1   = (double) (total_sum - sum0) / (double) w1;
        double between = (double) w0 * (double) w1 * (mean0 - mean1) * (mean0 - mean1);

        if (between > best)
        {
            best  = between;
            level = i;
        }
    }

    return (uint8_t) level;
}
