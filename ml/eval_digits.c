/*
 * eval_digits.c - accuracy of the 8 bit digit model on the 10000 MNIST test pictures
 *
 *     cc -O2 -DHOST_MVE_EMULATION -Icommon -Iapps/digit_touch -o eval_digits \
 *        ml/eval_digits.c common/nn/nn.c apps/digit_touch/model_digits.c
 *     ./eval_digits MNIST_FOLDER
 *
 * Runs the very engine and model file that go into the firmware, with the scalar kernels and with the
 * Helium kernels (on a PC through the C models of the intrinsics), and reports whether the two ever differ.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "model_digits.h"

static uint8_t * read_file (const char * dir, const char * name, long skip, long count)
{
    char path[1024];

    snprintf(path, sizeof(path), "%s/%s", dir, name);

    FILE * f = fopen(path, "rb");

    if (NULL == f)
    {
        fprintf(stderr, "cannot open %s\n", path);
        exit(1);
    }

    uint8_t * data = malloc((size_t) count);

    fseek(f, skip, SEEK_SET);
    if (fread(data, 1, (size_t) count, f) != (size_t) count)
    {
        fprintf(stderr, "%s is too short\n", path);
        exit(1);
    }

    fclose(f);

    return data;
}

int main (int argc, char ** argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: %s MNIST_FOLDER\n", argv[0]);

        return 2;
    }

    static int8_t arena[MODEL_DIGITS_ARENA_BYTES];
    uint8_t     * images = read_file(argv[1], "t10k-images-idx3-ubyte", 16, 10000L * 784);
    uint8_t     * labels = read_file(argv[1], "t10k-labels-idx1-ubyte", 8, 10000L);
    int           right  = 0;
    int           differ = 0;
    int           wrong_by_digit[10] = {0};

    for (int n = 0; n < 10000; n++)
    {
        int8_t input[784];
        int8_t scalar[10];

        for (int i = 0; i < 784; i++)
        {
            input[i] = (int8_t) ((int) images[((size_t) n * 784) + (size_t) i] - 128);
        }

        memcpy(scalar, nn_run(&g_model_digits, input, arena, NN_IMPL_SCALAR, NULL), 10);

        const int8_t * helium = nn_run(&g_model_digits, input, arena, NN_IMPL_HELIUM, NULL);
        int            best   = 0;

        differ += (0 != memcmp(scalar, helium, 10));
        for (int c = 1; c < 10; c++)
        {
            best = (scalar[c] > scalar[best]) ? c : best;
        }

        if (best == labels[n])
        {
            right++;
        }
        else
        {
            wrong_by_digit[labels[n]]++;
        }
    }

    printf("8 bit model: %d of 10000 test pictures right = %.2f %% (float model: %.2f %%)\n", right,
           (double) right / 100.0, (double) MODEL_DIGITS_FLOAT_ACCURACY_X100 / 100.0);
    printf("errors per digit:");
    for (int d = 0; d < 10; d++)
    {
        printf(" %d:%d", d, wrong_by_digit[d]);
    }

    printf("\nscalar and Helium kernels differ on %d pictures\n", differ);

    return (0 == differ) ? 0 : 1;
}
