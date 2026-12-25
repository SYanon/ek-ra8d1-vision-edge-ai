/*
 * test_nn.c - the inference engine
 *
 *   1. hand calculated values pin down the rounding rules
 *   2. random layers: the Helium kernels (on the C models of the intrinsics) against the scalar kernels
 *   3. the person detection model: both versions against the stored reference outputs
 */
#include <stdlib.h>

#include "model_person.h"
#include "nn/nn.h"
#include "test.h"

static uint32_t s_seed = 7U;

static uint32_t rnd (void)
{
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 17;
    s_seed ^= s_seed << 5;

    return s_seed;
}

static int rnd_range (int low, int high)
{
    return low + (int) (rnd() % (uint32_t) (high - low + 1));
}

/* One dense layer with a single weight of 1: output = requantised (input + bias). */
static int scale_one (int value, int32_t multiplier, int8_t shift, nn_impl_t impl)
{
    static const int8_t weight[1] = {1};
    int32_t             bias[1]   = {value};
    int32_t             mult[1]   = {multiplier};
    int8_t              sh[1]     = {shift};
    int8_t              in[1]     = {0};
    int8_t              arena[32];
    nn_layer_t          layer     =
    {
        .op       = NN_OP_DENSE, .kernel_h = 1, .kernel_w = 1, .stride_h = 1, .stride_w = 1,
        .act_min  = -128, .act_max = 127, .in_h = 1, .in_w = 1, .in_c = 1, .out_h = 1, .out_w = 1, .out_c = 1,
        .weights  = weight, .bias = bias, .bias_folded = bias, .multiplier = mult, .shift = sh
    };
    nn_model_t model = {.layers = &layer, .layer_count = 1, .in_h = 1, .in_w = 1, .in_c = 1, .out_count = 1,
                        .arena_bytes = 32};

    return nn_run(&model, in, arena, impl, NULL)[0];
}

static void test_rounding (void)
{
    const int32_t half = 1 << 30;      /* multiplier 0.5 */

    for (int impl = 0; impl < 2; impl++)
    {
        nn_impl_t k = (nn_impl_t) impl;

        /* Step 1 alone (shift 0): x * 0.5, rounded to nearest, a tie goes up (toward plus infinity). */
        CHECK_INT(scale_one(3, half, 0, k), 2);        /*  1.5 ->  2 */
        CHECK_INT(scale_one(-3, half, 0, k), -1);      /* -1.5 -> -1 */
        CHECK_INT(scale_one(1, half, 0, k), 1);        /*  0.5 ->  1 */
        CHECK_INT(scale_one(-1, half, 0, k), 0);       /* -0.5 ->  0 */
        CHECK_INT(scale_one(4, half, 0, k), 2);
        CHECK_INT(scale_one(-5, half, 0, k), -2);      /* -2.5 -> -2 */
        CHECK_INT(scale_one(-7, half, 0, k), -3);      /* -3.5 -> -3 */

        /* Both steps (shift -1): the result of step 1 is halved, and here a tie goes away from zero. */
        CHECK_INT(scale_one(2, half, -1, k), 1);       /*  1   ->  0.5 ->  1 */
        CHECK_INT(scale_one(-2, half, -1, k), -1);     /* -1   -> -0.5 -> -1 */
        CHECK_INT(scale_one(6, half, -1, k), 2);       /*  3   ->  1.5 ->  2 */
        CHECK_INT(scale_one(-6, half, -1, k), -2);     /* -3   -> -1.5 -> -2 */
        CHECK_INT(scale_one(5, half, -1, k), 2);       /*  2.5 ->  3   ->  1.5 ->  2: rounded twice */
        CHECK_INT(scale_one(-5, half, -1, k), -1);     /* -2.5 -> -2   -> -1 */
        CHECK_INT(scale_one(100, half, -3, k), 6);     /*  50 / 8 =  6.25 */
        CHECK_INT(scale_one(-100, half, -3, k), -6);
        CHECK_INT(scale_one(-108, half, -3, k), -7);   /* -54 / 8 = -6.75 */
        CHECK_INT(scale_one(-52, half, -2, k), -7);    /* -26 / 4 = -6.5 -> -7 */
        CHECK_INT(scale_one(52, half, -2, k), 7);

        /* Saturation to the int8 range. */
        CHECK_INT(scale_one(1000, half, 0, k), 127);
        CHECK_INT(scale_one(-1000, half, 0, k), -128);
    }
}

#define MAX_IN     (12 * 12 * 24)
#define MAX_OUT    (14 * 14 * 24)    /* padding can make the output larger than the input */

/* A layer with random geometry, weights and multipliers, run with both implementations. */
static void random_layer (nn_op_t op)
{
    static int8_t  weights[3 * 3 * 24 * 24];
    static int32_t bias[24];
    static int32_t folded[24];
    static int32_t mult[24];
    static int8_t  shift[24];
    static int8_t  in[MAX_IN];
    static int8_t  arena[2 * (MAX_OUT + 16)];
    static int8_t  keep[MAX_OUT];
    nn_layer_t     l;

    memset(&l, 0, sizeof(l));
    l.op       = (uint8_t) op;
    l.in_h     = (uint16_t) rnd_range(1, 12);
    l.in_w     = (uint16_t) rnd_range(1, 12);
    l.in_c     = (uint16_t) rnd_range(1, 24);
    l.kernel_h = 1;
    l.kernel_w = 1;
    l.stride_h = 1;
    l.stride_w = 1;

    if ((NN_OP_CONV == op) || (NN_OP_DEPTHWISE == op))
    {
        l.kernel_h = (uint8_t) rnd_range(1, 3);
        l.kernel_w = (uint8_t) rnd_range(1, 3);
        l.stride_h = (uint8_t) rnd_range(1, 2);
        l.stride_w = (uint8_t) rnd_range(1, 2);
        l.pad_top  = (uint8_t) rnd_range(0, l.kernel_h - 1);
        l.pad_left = (uint8_t) rnd_range(0, l.kernel_w - 1);
        if (NN_OP_CONV == op)
        {
            l.in_c = (uint16_t) rnd_range(1, 11);
        }
    }

    if (NN_OP_DENSE == op)
    {
        l.in_h = (uint16_t) rnd_range(1, 6);
        l.in_w = (uint16_t) rnd_range(1, 6);
        l.in_c = (uint16_t) rnd_range(1, 6);
        l.in_c = (uint16_t) (l.in_h * l.in_w * l.in_c);
        l.in_h = 1;
        l.in_w = 1;
    }

    /* "SAME" style output size: every position whose kernel touches the image at its top left corner. */
    l.out_h = (uint16_t) (((l.in_h + l.pad_top - 1) / l.stride_h) + 1);
    l.out_w = (uint16_t) (((l.in_w + l.pad_left - 1) / l.stride_w) + 1);
    l.out_c = (NN_OP_DEPTHWISE == op) ? l.in_c : (uint16_t) rnd_range(1, 24);

    l.in_offset  = (int16_t) rnd_range(-128, 128);
    l.out_offset = (int16_t) rnd_range(-128, 127);
    l.act_min    = (int8_t) rnd_range(-128, -100);
    l.act_max    = (int8_t) rnd_range(100, 127);

    int weight_count = (NN_OP_DEPTHWISE == op) ? (l.kernel_h * l.kernel_w * l.in_c) :
                       (l.out_c * l.kernel_h * l.kernel_w * l.in_c);

    for (int i = 0; i < weight_count; i++)
    {
        weights[i] = (int8_t) rnd_range(-127, 127);
    }

    for (int i = 0; i < (l.in_h * l.in_w * l.in_c); i++)
    {
        in[i] = (int8_t) rnd_range(-128, 127);
    }

    int per_channel = weight_count / l.out_c;

    for (int c = 0; c < l.out_c; c++)
    {
        int32_t sum = 0;

        bias[c]  = rnd_range(-20000, 20000);
        mult[c]  = (int32_t) ((1U << 30) + (rnd() >> 2));           /* 0.5 .. 1.0 */
        shift[c] = (int8_t) rnd_range(-12, (0 == rnd_range(0, 9)) ? 1 : -3);

        if (NN_OP_DEPTHWISE != op)
        {
            for (int i = 0; i < per_channel; i++)
            {
                sum += weights[(c * per_channel) + i];
            }
        }

        folded[c] = bias[c] + (l.in_offset * sum);
    }

    l.weights     = weights;
    l.bias        = bias;
    l.bias_folded = folded;
    l.multiplier  = mult;
    l.shift       = shift;

    int        out_count = l.out_h * l.out_w * l.out_c;
    nn_model_t model     = {.layers = &l, .layer_count = 1, .in_h = l.in_h, .in_w = l.in_w, .in_c = l.in_c,
                            .out_count = (uint16_t) out_count, .arena_bytes = (uint32_t) (2 * (MAX_OUT + 16))};

    CHECK(out_count <= MAX_OUT);
    if (out_count > MAX_OUT)
    {
        return;
    }

    memset(arena, 0x55, sizeof(arena));
    memcpy(keep, nn_run(&model, in, arena, NN_IMPL_SCALAR, NULL), (size_t) out_count);

    /* The byte after the last output must stay untouched: no kernel may write beyond its output. */
    CHECK_INT(arena[out_count], 0x55);

    memset(arena, 0x55, sizeof(arena));
    const int8_t * vec = nn_run(&model, in, arena, NN_IMPL_HELIUM, NULL);

    CHECK(0 == memcmp(keep, vec, (size_t) out_count));
    CHECK_INT(arena[out_count], 0x55);
}

static void test_pool (void)
{
    /* 2x2 image, one channel, pooled to 1x1. */
    const int8_t in[4] = {-3, -4, -4, -4};
    int8_t       arena[32];
    nn_layer_t   l     =
    {
        .op      = NN_OP_AVG_POOL, .kernel_h = 2, .kernel_w = 2, .stride_h = 2, .stride_w = 2,
        .act_min = -128, .act_max = 127, .in_h = 2, .in_w = 2, .in_c = 1, .out_h = 1, .out_w = 1, .out_c = 1
    };
    nn_model_t model = {.layers = &l, .layer_count = 1, .in_h = 2, .in_w = 2, .in_c = 1, .out_count = 1,
                        .arena_bytes = 32};

    CHECK_INT(nn_run(&model, in, arena, NN_IMPL_SCALAR, NULL)[0], -4);     /* -15 / 4 = -3.75 */
    l.op = NN_OP_MAX_POOL;
    CHECK_INT(nn_run(&model, in, arena, NN_IMPL_SCALAR, NULL)[0], -3);
}

static uint32_t s_fake_clock;

static uint32_t fake_clock (void)
{
    s_fake_clock += 5U;

    return s_fake_clock;
}

static void test_person_model (void)
{
    static int8_t   arena[80000];
    static uint32_t layer_us[64];
    const nn_model_t * m = &g_model_person;
    float              p[2];

    CHECK(m->arena_bytes <= sizeof(arena));
    CHECK(m->layer_count <= 64);
    CHECK_INT(m->out_count, 2);
    CHECK_INT(nn_selftest(m, &g_model_person_test_input[0][0], &g_model_person_test_output[0][0], MODEL_PERSON_TESTS,
                          arena), 0);

    /* Stored inputs 0 and 1 are the two example pictures of TensorFlow Lite Micro, byte for byte. The expected
     * outputs are what TensorFlow Lite Micro (compiled with TFLITE_SINGLE_ROUNDING=0) computes for them in
     * front of its SOFTMAX, index 0 = no person, index 1 = person. See docs/07_verification.md. */
    const int8_t * out = nn_run(m, g_model_person_test_input[0], arena, NN_IMPL_HELIUM, NULL);
    CHECK_INT(out[0], -112);
    CHECK_INT(out[1], 110);
    nn_softmax(m, out, p);
    CHECK(p[1] > 0.9f);
    CHECK((p[0] + p[1]) > 0.999f && (p[0] + p[1]) < 1.001f);

    nn_profile_t profile = {.clock_us = fake_clock, .layer_us = layer_us};
    out = nn_run(m, g_model_person_test_input[1], arena, NN_IMPL_SCALAR, &profile);
    CHECK_INT(out[0], 38);
    CHECK_INT(out[1], -39);
    nn_softmax(m, out, p);
    CHECK(p[0] > 0.7f);
    CHECK_INT(layer_us[0], 5);
    CHECK_INT(layer_us[m->layer_count - 1], 5);
}

TEST_MAIN_BEGIN("test_nn")

CHECK(nn_helium_built());
test_rounding();

for (int i = 0; i < 300; i++)
{
    random_layer(NN_OP_CONV);
    random_layer(NN_OP_CONV_1X1);
    random_layer(NN_OP_DEPTHWISE);
    random_layer(NN_OP_DENSE);
}

test_pool();
test_person_model();

TEST_MAIN_END
