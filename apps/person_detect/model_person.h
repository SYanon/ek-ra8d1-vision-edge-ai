/*
 * model_person.h - GENERATED FILE, do not edit
 *
 * Model: person_detect.tflite (300568 bytes)
 * Converted by ml/convert_tflite.py for the engine in common/nn.
 *
 * The weights are those of the person detection example model of TensorFlow Lite Micro
 * (tensorflow/lite/micro/models/person_detect.tflite in github.com/tensorflow/tflite-micro).
 * The stored test inputs are made from the two example pictures of the same project.
 * Copyright The TensorFlow Authors, Apache License 2.0. See LICENSES/NOTICE.md and
 * LICENSES/Apache-2.0.txt.
 */
#ifndef MODEL_PERSON_H
#define MODEL_PERSON_H

#include "nn/nn.h"

#define MODEL_PERSON_TESTS          (3)
#define MODEL_PERSON_ARENA_BYTES    (73728)
#define MODEL_PERSON_LAYERS         (29)

extern const nn_model_t g_model_person;
extern const int8_t     g_model_person_test_input[MODEL_PERSON_TESTS][9216];
extern const int8_t     g_model_person_test_output[MODEL_PERSON_TESTS][2];

#endif
