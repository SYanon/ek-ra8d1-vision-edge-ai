/*
 * mnist_train.c - trains the digit network from scratch, in plain C
 *
 *     cc -O3 -o mnist_train ml/mnist_train.c -lm
 *     ./mnist_train MNIST_FOLDER OUTPUT_FILE [EPOCHS]
 *
 * MNIST_FOLDER holds the four unpacked MNIST files (see mnist_unpack.py).
 * OUTPUT_FILE receives the trained weights as text, plus the value ranges
 * that quantize_digits.py needs to turn them into an 8 bit model.
 *
 * Network (the firmware runs the same layers with the engine in common/nn):
 *
 *   28x28x1 picture
 *   conv 3x3, 12 filters, ReLU      -> 26x26x12
 *   max pool 2x2                    -> 13x13x12
 *   conv 3x3, 24 filters, ReLU      -> 11x11x24
 *   max pool 2x2                    -> 5x5x24
 *   dense                           -> 10 values, one per digit
 *
 * Training is stochastic gradient descent with momentum on the cross entropy
 * loss, 32 pictures per step. Every training picture is distorted a little
 * (shifted, rotated, scaled, thicker or thinner strokes), because digits
 * drawn with a finger on a touch panel do not look exactly like the scanned
 * handwriting in MNIST.
 *
 * No library is used: forward pass, backward pass and optimiser are written
 * out below, which makes this file a compact example of how a small CNN
 * learns.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IMG        28
#define F1         12                  /* filters of the first convolution  */
#define F2         24                  /* filters of the second convolution */
#define C1         26                  /* 28 - 3 + 1 */
#define P1         13
#define C2         11                  /* 13 - 3 + 1 */
#define P2         5
#define FLAT       (P2 * P2 * F2)
#define CLASSES    10
#define BATCH      32

typedef struct
{
    float w1[F1 * 9];                  /* [filter][ky][kx]            */
    float b1[F1];
    float w2[F2 * 9 * F1];             /* [filter][ky][kx][channel]   */
    float b2[F2];
    float w3[CLASSES * FLAT];          /* [class][input]              */
    float b3[CLASSES];
} params_t;

#define PARAM_COUNT    (sizeof(params_t) / sizeof(float))

/* Everything the forward pass computes for one picture. The backward pass needs it again. */
typedef struct
{
    float x[IMG * IMG];
    float a1[C1 * C1 * F1];            /* row, column, channel order, like the firmware */
    int   i1[P1 * P1 * F1];            /* which a1 element won each pooling window       */
    float p1[P1 * P1 * F1];
    float a2[C2 * C2 * F2];
    int   i2[FLAT];
    float p2[FLAT];
    float logits[CLASSES];
    float prob[CLASSES];
} act_t;

static uint32_t s_rng = 20261223U;

static uint32_t rnd (void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;

    return s_rng;
}

static float rnd_uniform (float low, float high)
{
    return low + ((high - low) * ((float) (rnd() >> 8) / 16777216.0f));
}

static float rnd_normal (void)
{
    float sum = 0.0f;                  /* sum of 12 uniform numbers: close enough to a bell curve */

    for (int i = 0; i < 12; i++)
    {
        sum += rnd_uniform(0.0f, 1.0f);
    }

    return sum - 6.0f;
}

/*******************************************************************************************************************
 * Data
 ******************************************************************************************************************/

static uint8_t * read_file (const char * dir, const char * name, long skip, long expect)
{
    char path[1024];

    snprintf(path, sizeof(path), "%s/%s", dir, name);

    FILE * f = fopen(path, "rb");

    if (NULL == f)
    {
        fprintf(stderr, "cannot open %s (run mnist_unpack.py first)\n", path);
        exit(1);
    }

    uint8_t * data = malloc((size_t) expect);

    fseek(f, skip, SEEK_SET);
    if (fread(data, 1, (size_t) expect, f) != (size_t) expect)
    {
        fprintf(stderr, "%s is too short\n", path);
        exit(1);
    }

    fclose(f);

    return data;
}

/* A slightly distorted copy of a picture, values 0..1. */
static void augment (const uint8_t * src, float * dst)
{
    float angle = rnd_uniform(-0.21f, 0.21f);              /* about 12 degrees either way */
    float scale = rnd_uniform(0.85f, 1.15f);
    float shear = rnd_uniform(-0.15f, 0.15f);
    float dx    = rnd_uniform(-2.5f, 2.5f);
    float dy    = rnd_uniform(-2.5f, 2.5f);
    float ca    = cosf(angle) / scale;
    float sa    = sinf(angle) / scale;
    float tmp[IMG * IMG];

    for (int y = 0; y < IMG; y++)
    {
        for (int x = 0; x < IMG; x++)
        {
            /* Where does this output pixel come from in the source picture? */
            float u  = (float) x - 13.5f - dx;
            float v  = (float) y - 13.5f - dy;
            float sx = (ca * u) + ((sa + shear) * v) + 13.5f;
            float sy = (-sa * u) + (ca * v) + 13.5f;
            int   x0 = (int) floorf(sx);
            int   y0 = (int) floorf(sy);
            float fx = sx - (float) x0;
            float fy = sy - (float) y0;
            float p[4];

            for (int i = 0; i < 4; i++)
            {
                int xx = x0 + (i & 1);
                int yy = y0 + (i >> 1);

                p[i] = ((xx >= 0) && (xx < IMG) && (yy >= 0) && (yy < IMG)) ? (float) src[(yy * IMG) + xx] : 0.0f;
            }

            tmp[(y * IMG) + x] = ((p[0] * (1.0f - fx) * (1.0f - fy)) + (p[1] * fx * (1.0f - fy)) +
                                  (p[2] * (1.0f - fx) * fy) + (p[3] * fx * fy)) / 255.0f;
        }
    }

    /* Thicker or thinner strokes: blend with the brightest or darkest neighbour. */
    uint32_t choice = rnd() % 10U;
    float    amount = rnd_uniform(0.3f, 1.0f);

    if (choice >= 5U)
    {
        memcpy(dst, tmp, sizeof(tmp));

        return;
    }

    for (int y = 0; y < IMG; y++)
    {
        for (int x = 0; x < IMG; x++)
        {
            float best = tmp[(y * IMG) + x];

            for (int j = -1; j <= 1; j++)
            {
                for (int i = -1; i <= 1; i++)
                {
                    int   xx = x + i;
                    int   yy = y + j;
                    float v  = ((xx >= 0) && (xx < IMG) && (yy >= 0) && (yy < IMG)) ? tmp[(yy * IMG) + xx] : 0.0f;

                    if (choice < 3U)
                    {
                        best = (v > best) ? v : best;       /* thicker */
                    }
                    else
                    {
                        best = (v < best) ? v : best;       /* thinner */
                    }
                }
            }

            dst[(y * IMG) + x] = tmp[(y * IMG) + x] + (amount * (best - tmp[(y * IMG) + x]));
        }
    }
}

/*******************************************************************************************************************
 * Forward pass
 ******************************************************************************************************************/

static void forward (const params_t * p, act_t * a)
{
    /* conv 1 + ReLU */
    for (int oy = 0; oy < C1; oy++)
    {
        for (int ox = 0; ox < C1; ox++)
        {
            float win[9];

            for (int k = 0; k < 9; k++)
            {
                win[k] = a->x[((oy + (k / 3)) * IMG) + ox + (k % 3)];
            }

            float * out = &a->a1[((oy * C1) + ox) * F1];

            for (int f = 0; f < F1; f++)
            {
                const float * w   = &p->w1[f * 9];
                float         sum = p->b1[f];

                for (int k = 0; k < 9; k++)
                {
                    sum += win[k] * w[k];
                }

                out[f] = (sum > 0.0f) ? sum : 0.0f;
            }
        }
    }

    /* max pool 1 */
    for (int oy = 0; oy < P1; oy++)
    {
        for (int ox = 0; ox < P1; ox++)
        {
            for (int f = 0; f < F1; f++)
            {
                int   best_i = ((((oy * 2) * C1) + (ox * 2)) * F1) + f;
                float best   = a->a1[best_i];

                for (int k = 1; k < 4; k++)
                {
                    int i = (((((oy * 2) + (k >> 1)) * C1) + (ox * 2) + (k & 1)) * F1) + f;

                    if (a->a1[i] > best)
                    {
                        best   = a->a1[i];
                        best_i = i;
                    }
                }

                a->p1[(((oy * P1) + ox) * F1) + f] = best;
                a->i1[(((oy * P1) + ox) * F1) + f] = best_i;
            }
        }
    }

    /* conv 2 + ReLU: each kernel row is 3 * F1 neighbouring values in p1 and in the weights */
    for (int oy = 0; oy < C2; oy++)
    {
        for (int ox = 0; ox < C2; ox++)
        {
            float * out = &a->a2[((oy * C2) + ox) * F2];

            for (int f = 0; f < F2; f++)
            {
                float sum = p->b2[f];

                for (int ky = 0; ky < 3; ky++)
                {
                    const float * in = &a->p1[(((oy + ky) * P1) + ox) * F1];
                    const float * w  = &p->w2[((f * 3) + ky) * 3 * F1];

                    for (int k = 0; k < (3 * F1); k++)
                    {
                        sum += in[k] * w[k];
                    }
                }

                out[f] = (sum > 0.0f) ? sum : 0.0f;
            }
        }
    }

    /* max pool 2 (the last row and column of the 11x11 map are not used, as in the firmware) */
    for (int oy = 0; oy < P2; oy++)
    {
        for (int ox = 0; ox < P2; ox++)
        {
            for (int f = 0; f < F2; f++)
            {
                int   best_i = ((((oy * 2) * C2) + (ox * 2)) * F2) + f;
                float best   = a->a2[best_i];

                for (int k = 1; k < 4; k++)
                {
                    int i = (((((oy * 2) + (k >> 1)) * C2) + (ox * 2) + (k & 1)) * F2) + f;

                    if (a->a2[i] > best)
                    {
                        best   = a->a2[i];
                        best_i = i;
                    }
                }

                a->p2[(((oy * P2) + ox) * F2) + f] = best;
                a->i2[(((oy * P2) + ox) * F2) + f] = best_i;
            }
        }
    }

    /* dense + softmax */
    float top = -1e30f;

    for (int c = 0; c < CLASSES; c++)
    {
        const float * w   = &p->w3[c * FLAT];
        float         sum = p->b3[c];

        for (int k = 0; k < FLAT; k++)
        {
            sum += a->p2[k] * w[k];
        }

        a->logits[c] = sum;
        top          = (sum > top) ? sum : top;
    }

    float total = 0.0f;

    for (int c = 0; c < CLASSES; c++)
    {
        a->prob[c] = expf(a->logits[c] - top);
        total     += a->prob[c];
    }

    for (int c = 0; c < CLASSES; c++)
    {
        a->prob[c] /= total;
    }
}

/*******************************************************************************************************************
 * Backward pass: adds the gradient of the loss for one picture to g
 ******************************************************************************************************************/

static void backward (const params_t * p, const act_t * a, int label, params_t * g)
{
    static float d_p2[FLAT];
    static float d_a2[C2 * C2 * F2];
    static float d_p1[P1 * P1 * F1];
    static float d_a1[C1 * C1 * F1];

    /* Softmax with cross entropy has a famously simple gradient: probability minus target. */
    memset(d_p2, 0, sizeof(d_p2));
    for (int c = 0; c < CLASSES; c++)
    {
        float   d  = a->prob[c] - ((c == label) ? 1.0f : 0.0f);
        float * gw = &g->w3[c * FLAT];
        const float * w = &p->w3[c * FLAT];

        g->b3[c] += d;
        for (int k = 0; k < FLAT; k++)
        {
            gw[k]   += d * a->p2[k];
            d_p2[k] += d * w[k];
        }
    }

    /* Through the pooling: only the element that won gets the gradient. ReLU: none where the output was 0. */
    memset(d_a2, 0, sizeof(d_a2));
    for (int k = 0; k < FLAT; k++)
    {
        if (a->p2[k] > 0.0f)
        {
            d_a2[a->i2[k]] = d_p2[k];
        }
    }

    memset(d_p1, 0, sizeof(d_p1));
    for (int oy = 0; oy < C2; oy++)
    {
        for (int ox = 0; ox < C2; ox++)
        {
            for (int f = 0; f < F2; f++)
            {
                float d = d_a2[(((oy * C2) + ox) * F2) + f];

                if (0.0f == d)
                {
                    continue;
                }

                g->b2[f] += d;
                for (int ky = 0; ky < 3; ky++)
                {
                    const float * in  = &a->p1[(((oy + ky) * P1) + ox) * F1];
                    float       * din = &d_p1[(((oy + ky) * P1) + ox) * F1];
                    const float * w   = &p->w2[((f * 3) + ky) * 3 * F1];
                    float       * gw  = &g->w2[((f * 3) + ky) * 3 * F1];

                    for (int k = 0; k < (3 * F1); k++)
                    {
                        gw[k]  += d * in[k];
                        din[k] += d * w[k];
                    }
                }
            }
        }
    }

    memset(d_a1, 0, sizeof(d_a1));
    for (int k = 0; k < (P1 * P1 * F1); k++)
    {
        if (a->p1[k] > 0.0f)
        {
            d_a1[a->i1[k]] = d_p1[k];
        }
    }

    for (int oy = 0; oy < C1; oy++)
    {
        for (int ox = 0; ox < C1; ox++)
        {
            for (int f = 0; f < F1; f++)
            {
                float d = d_a1[(((oy * C1) + ox) * F1) + f];

                if (0.0f == d)
                {
                    continue;
                }

                g->b1[f] += d;
                for (int k = 0; k < 9; k++)
                {
                    g->w1[(f * 9) + k] += d * a->x[((oy + (k / 3)) * IMG) + ox + (k % 3)];
                }
            }
        }
    }
}

/*******************************************************************************************************************
 * Main
 ******************************************************************************************************************/

static int argmax (const float * v)
{
    int best = 0;

    for (int c = 1; c < CLASSES; c++)
    {
        best = (v[c] > v[best]) ? c : best;
    }

    return best;
}

static float evaluate (const params_t * p, const uint8_t * images, const uint8_t * labels, int count)
{
    static act_t a;
    int          right = 0;

    for (int n = 0; n < count; n++)
    {
        for (int i = 0; i < (IMG * IMG); i++)
        {
            a.x[i] = (float) images[((size_t) n * IMG * IMG) + (size_t) i] / 255.0f;
        }

        forward(p, &a);
        right += (argmax(a.logits) == labels[n]);
    }

    return (100.0f * (float) right) / (float) count;
}

static void write_values (FILE * f, const float * v, int count)
{
    for (int i = 0; i < count; i++)
    {
        fprintf(f, "%.9g%c", (double) v[i], (((i % 8) == 7) || (i == (count - 1))) ? '\n' : ' ');
    }
}

int main (int argc, char ** argv)
{
    if (argc < 3)
    {
        fprintf(stderr, "usage: %s MNIST_FOLDER OUTPUT_FILE [EPOCHS]\n", argv[0]);

        return 2;
    }

    int       epochs       = (argc > 3) ? atoi(argv[3]) : 8;
    uint8_t * train_images = read_file(argv[1], "train-images-idx3-ubyte", 16, 60000L * IMG * IMG);
    uint8_t * train_labels = read_file(argv[1], "train-labels-idx1-ubyte", 8, 60000L);
    uint8_t * test_images  = read_file(argv[1], "t10k-images-idx3-ubyte", 16, 10000L * IMG * IMG);
    uint8_t * test_labels  = read_file(argv[1], "t10k-labels-idx1-ubyte", 8, 10000L);

    static params_t p;                 /* the weights                         */
    static params_t g;                 /* gradient summed over one batch      */
    static params_t v;                 /* momentum: a running mean of updates */
    static act_t    a;
    static int      order[60000];

    /* Start with small random weights. The spread sqrt(2 / inputs) keeps the signal size steady from
     * layer to layer when ReLU is used (He initialisation). */
    for (int i = 0; i < (F1 * 9); i++)
    {
        p.w1[i] = rnd_normal() * sqrtf(2.0f / 9.0f);
    }

    for (int i = 0; i < (F2 * 9 * F1); i++)
    {
        p.w2[i] = rnd_normal() * sqrtf(2.0f / (9.0f * F1));
    }

    for (int i = 0; i < (CLASSES * FLAT); i++)
    {
        p.w3[i] = rnd_normal() * sqrtf(1.0f / FLAT);
    }

    for (int i = 0; i < 60000; i++)
    {
        order[i] = i;
    }

    printf("%d parameters, %d epochs\n", (int) PARAM_COUNT, epochs);

    for (int epoch = 0; epoch < epochs; epoch++)
    {
        /* Large steps first, smaller ones toward the end. */
        float rate  = 0.02f * powf(0.35f, floorf((3.0f * (float) epoch) / (float) epochs));
        float loss  = 0.0f;
        int   right = 0;

        for (int i = 59999; i > 0; i--)                    /* a new random order every epoch */
        {
            int j = (int) (rnd() % (uint32_t) (i + 1));
            int t = order[i];

            order[i] = order[j];
            order[j] = t;
        }

        for (int start = 0; (start + BATCH) <= 60000; start += BATCH)
        {
            memset(&g, 0, sizeof(g));

            for (int b = 0; b < BATCH; b++)
            {
                int n = order[start + b];

                augment(&train_images[(size_t) n * IMG * IMG], a.x);
                forward(&p, &a);
                backward(&p, &a, train_labels[n], &g);
                loss  -= logf(a.prob[train_labels[n]] + 1e-12f);
                right += (argmax(a.logits) == train_labels[n]);
            }

            /* One step downhill, with momentum: 90 % of the previous step is added to the new one. */
            float * pw = (float *) &p;
            float * gw = (float *) &g;
            float * vw = (float *) &v;

            for (size_t i = 0; i < PARAM_COUNT; i++)
            {
                vw[i]  = (0.9f * vw[i]) - (rate * (gw[i] / (float) BATCH));
                pw[i] += vw[i];
            }
        }

        printf("epoch %d: rate %.4f, loss %.4f, training accuracy %.2f %% (distorted pictures), test accuracy %.2f %%\n",
               epoch + 1, (double) rate, (double) (loss / 60000.0f), (double) ((100.0f * (float) right) / 60000.0f),
               (double) evaluate(&p, test_images, test_labels, 10000));
        fflush(stdout);
    }

    /* Value ranges for the quantisation, measured on 10000 training pictures (half of them distorted). */
    float a1_max    = 0.0f;
    float a2_max    = 0.0f;
    float logit_min = 0.0f;
    float logit_max = 0.0f;

    for (int n = 0; n < 10000; n++)
    {
        if (0 == (n & 1))
        {
            for (int i = 0; i < (IMG * IMG); i++)
            {
                a.x[i] = (float) train_images[((size_t) n * IMG * IMG) + (size_t) i] / 255.0f;
            }
        }
        else
        {
            augment(&train_images[(size_t) n * IMG * IMG], a.x);
        }

        forward(&p, &a);

        for (int i = 0; i < (C1 * C1 * F1); i++)
        {
            a1_max = (a.a1[i] > a1_max) ? a.a1[i] : a1_max;
        }

        for (int i = 0; i < (C2 * C2 * F2); i++)
        {
            a2_max = (a.a2[i] > a2_max) ? a.a2[i] : a2_max;
        }

        for (int c = 0; c < CLASSES; c++)
        {
            logit_min = (a.logits[c] < logit_min) ? a.logits[c] : logit_min;
            logit_max = (a.logits[c] > logit_max) ? a.logits[c] : logit_max;
        }
    }

    float accuracy = evaluate(&p, test_images, test_labels, 10000);
    FILE * f       = fopen(argv[2], "w");

    if (NULL == f)
    {
        fprintf(stderr, "cannot write %s\n", argv[2]);

        return 1;
    }

    fprintf(f, "digits-float-model 1\n");
    fprintf(f, "conv %d 3 3 1\n", F1);
    write_values(f, p.w1, F1 * 9);
    write_values(f, p.b1, F1);
    fprintf(f, "conv %d 3 3 %d\n", F2, F1);
    write_values(f, p.w2, F2 * 9 * F1);
    write_values(f, p.b2, F2);
    fprintf(f, "dense %d %d\n", CLASSES, FLAT);
    write_values(f, p.w3, CLASSES * FLAT);
    write_values(f, p.b3, CLASSES);
    fprintf(f, "ranges %.9g %.9g %.9g %.9g\n", (double) a1_max, (double) a2_max, (double) logit_min,
            (double) logit_max);
    fprintf(f, "accuracy %.2f\n", (double) accuracy);
    fclose(f);

    printf("float model: test accuracy %.2f %%, written to %s\n", (double) accuracy, argv[2]);

    return 0;
}
