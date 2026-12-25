/*
 * PC program that compares the inference engine in common/nn with TensorFlow Lite Micro. run.sh builds
 * and calls it.
 *
 *   compare inputs FOLDER   writes the test inputs stored in the model file as FOLDER/input_N.raw
 *   compare check FOLDER    runs the engine layer by layer on the same inputs and compares every value
 *                           with the operator outputs that tflm_ref wrote to
 *                           FOLDER/tflm_double_input_N and FOLDER/tflm_single_input_N
 *
 * The engine implements double rounding. "check" therefore demands zero differences against the double
 * rounding build of TensorFlow Lite Micro and only reports the differences against the single rounding
 * build. It ends with exit code 0 if the engine is bit exact, with 1 otherwise.
 *
 * The Helium kernels run here through the C models of the intrinsics (common/util/mve_emu.h). The real
 * instructions are tested by the self-test of the firmware on the board.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "model_person.h"
#include "nn/nn.h"

#define INPUT_BYTES    (96 * 96)
#define MAX_TENSOR     (65536)

static const char * const s_mode[2] = {"double", "single"};
static const char * const s_impl[2] = {"scalar kernels", "Helium kernels"};

static long read_file (const char * path, uint8_t * buf, long max)
{
    FILE * f = fopen(path, "rb");

    if (NULL == f)
    {
        return -1;
    }

    long n = (long) fread(buf, 1, (size_t) max, f);

    fclose(f);

    return n;
}

/* Reads the output of operator "index" of one TensorFlow Lite Micro run. The file name contains the name
 * of the operator, which this program does not need to know. */
static long read_operator (const char * folder, const char * mode, int input, int index, uint8_t * buf)
{
    static const char * const names[] = {"DEPTHWISE_CONV_2D", "CONV_2D", "AVERAGE_POOL_2D", "SOFTMAX"};
    char                      path[1024];

    for (unsigned k = 0; k < (sizeof(names) / sizeof(names[0])); k++)
    {
        snprintf(path, sizeof(path), "%s/tflm_%s_input_%d/op_%02d_%s.bin", folder, mode, input, index, names[k]);

        long n = read_file(path, buf, MAX_TENSOR);

        if (n >= 0)
        {
            return n;
        }
    }

    return -1;
}

static int write_inputs (const char * folder)
{
    char path[1024];

    for (int t = 0; t < MODEL_PERSON_TESTS; t++)
    {
        snprintf(path, sizeof(path), "%s/input_%d.raw", folder, t);

        FILE * f = fopen(path, "wb");

        if ((NULL == f) || (INPUT_BYTES != fwrite(g_model_person_test_input[t], 1, INPUT_BYTES, f)))
        {
            printf("cannot write %s\n", path);

            return 1;
        }

        fclose(f);
        printf("  %s, %d bytes, stored outputs of the engine [%d, %d]\n", path, INPUT_BYTES,
               g_model_person_test_output[t][0], g_model_person_test_output[t][1]);
    }

    return 0;
}

static int check (const char * folder)
{
    static int8_t  arena[MODEL_PERSON_ARENA_BYTES];
    static uint8_t ref[MAX_TENSOR];
    int            bad = 0;

    for (int t = 0; t < MODEL_PERSON_TESTS; t++)
    {
        printf("input %d\n", t);

        for (int mode = 0; mode < 2; mode++)
        {
            for (int impl = 0; impl < 2; impl++)
            {
                long total      = 0;
                long differ     = 0;
                int  layers_bad = 0;
                int  largest    = 0;

                for (int k = 1; k <= (int) g_model_person.layer_count; k++)
                {
                    /* The first k layers of the model form a model of their own. Its result is the output
                     * of layer k. */
                    nn_model_t         part = g_model_person;
                    const nn_layer_t * last = &part.layers[k - 1];
                    long               size = (long) last->out_h * (long) last->out_w * (long) last->out_c;

                    part.layer_count = (uint16_t) k;

                    const int8_t * out = nn_run(&part, g_model_person_test_input[t], arena, (nn_impl_t) impl, NULL);
                    long           n   = read_operator(folder, s_mode[mode], t, k - 1, ref);

                    if (n != size)
                    {
                        printf("  layer %d: the reference has %ld values, the engine %ld\n", k - 1, n, size);
                        bad++;
                        continue;
                    }

                    long d = 0;

                    for (long i = 0; i < size; i++)
                    {
                        int diff = (int) out[i] - (int) (int8_t) ref[i];

                        diff = (diff < 0) ? -diff : diff;
                        if (diff > 0)
                        {
                            d++;
                            largest = (diff > largest) ? diff : largest;
                        }
                    }

                    total      += size;
                    differ     += d;
                    layers_bad += (d > 0) ? 1 : 0;
                }

                printf("  %s against %s rounding: %ld values in %d layers, %ld differ in %d layers, largest "
                       "difference %d\n", s_impl[impl], s_mode[mode], total, (int) g_model_person.layer_count,
                       differ, layers_bad, largest);

                if (0 == mode)
                {
                    bad += (differ > 0) ? 1 : 0;
                }
            }
        }

        /* The last step. TensorFlow Lite Micro computes the softmax in fixed point, the firmware in
         * floating point from the same two values, so the two are close and not identical. */
        float          p[2];
        const int8_t * out = nn_run(&g_model_person, g_model_person_test_input[t], arena, NN_IMPL_SCALAR, NULL);

        nn_softmax(&g_model_person, out, p);

        for (int mode = 0; mode < 2; mode++)
        {
            long n = read_operator(folder, s_mode[mode], t, (int) g_model_person.layer_count + 1, ref);

            if (2 != n)
            {
                printf("  no softmax output of the %s rounding build\n", s_mode[mode]);
                bad++;
                continue;
            }

            double reference = ((double) (int8_t) ref[1] + 128.0) / 256.0;
            double delta     = (double) p[1] - reference;

            delta = (delta < 0.0) ? -delta : delta;
            printf("  person score: engine %.1f %%, %s rounding build %.1f %% (softmax output %d)\n",
                   (double) p[1] * 100.0, s_mode[mode], reference * 100.0, (int) (int8_t) ref[1]);

            if ((0 == mode) && (delta > 0.005))
            {
                printf("  the scores are further apart than half a percent\n");
                bad++;
            }
        }
    }

    printf("%s\n", (0 == bad) ? "RESULT: bit exact with TensorFlow Lite Micro (double rounding) on every layer"
           : "RESULT: DIFFERENCES FOUND");

    return (0 == bad) ? 0 : 1;
}

int main (int argc, char ** argv)
{
    if ((3 == argc) && (0 == strcmp(argv[1], "inputs")))
    {
        return write_inputs(argv[2]);
    }

    if ((3 == argc) && (0 == strcmp(argv[1], "check")))
    {
        return check(argv[2]);
    }

    printf("usage: compare inputs FOLDER\n       compare check FOLDER\n");

    return 2;
}
