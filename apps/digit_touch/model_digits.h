/*
 * model_digits.h - GENERATED FILE, do not edit
 *
 * Digit recogniser trained on MNIST by ml/mnist_train.c (float test accuracy 99.04 %),
 * quantised to 8 bit by ml/quantize_digits.py for the engine in common/nn.
 *
 * The weights were trained on the MNIST database of handwritten digits by Yann LeCun,
 * Corinna Cortes and Christopher J. C. Burges, and the ten stored test inputs are pictures
 * from its test set. See LICENSES/NOTICE.md.
 */
#ifndef MODEL_DIGITS_H
#define MODEL_DIGITS_H

#include "nn/nn.h"

#define MODEL_DIGITS_TESTS          (10)
#define MODEL_DIGITS_ARENA_BYTES    (16224)
#define MODEL_DIGITS_LAYERS         (5)
#define MODEL_DIGITS_FLOAT_ACCURACY_X100    (9904)
#define MODEL_DIGITS_INT8_ACCURACY_X100    (9900)

extern const nn_model_t g_model_digits;
extern const int8_t     g_model_digits_test_input[MODEL_DIGITS_TESTS][784];
extern const int8_t     g_model_digits_test_output[MODEL_DIGITS_TESTS][10];

#endif
