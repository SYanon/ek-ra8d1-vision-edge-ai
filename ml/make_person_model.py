#!/usr/bin/env python3
"""Rebuilds apps/person_detect/model_person.c and .h from a clone of TensorFlow Lite Micro.

    git clone https://github.com/tensorflow/tflite-micro
    python3 ml/make_person_model.py PATH_TO_THE_CLONE [--dump FOLDER]

This is convert_tflite.py with the arguments that belong to the person detection model: its title, the
notice about origin and licence, and the three stored test inputs.

  input 0  person.bmp, bytes taken as int8 model input (this is how the TensorFlow Lite Micro example
           feeds it, and it is the natural picture of a person)
  input 1  no_person.bmp, bytes taken as int8 model input (how the example feeds it. The file is an
           ordinary gray picture, so this input is not a natural picture. It is a test vector only)
  input 2  no_person.bmp as an ordinary gray picture, input = pixel - 128 (a giraffe, the picture the
           application shows as its second stored picture)

--dump writes the output of every layer for every input into FOLDER, for comparisons with another
implementation.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import convert_tflite           # noqa: E402

NOTICE = [
    'The weights are those of the person detection example model of TensorFlow Lite Micro',
    '(tensorflow/lite/micro/models/person_detect.tflite in github.com/tensorflow/tflite-micro).',
    'The stored test inputs are made from the two example pictures of the same project.',
    'Copyright The TensorFlow Authors, Apache License 2.0. See LICENSES/NOTICE.md and',
    'LICENSES/Apache-2.0.txt.',
]


def main(argv):
    if len(argv) not in (2, 4) or (len(argv) == 4 and argv[2] != '--dump'):
        print(__doc__)
        return 2

    micro = os.path.join(argv[1], 'tensorflow', 'lite', 'micro')
    pictures = os.path.join(micro, 'examples', 'person_detection', 'testdata')
    out_dir = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'apps', 'person_detect')

    args = ['convert_tflite.py', os.path.join(micro, 'models', 'person_detect.tflite'), 'person',
            os.path.normpath(out_dir), '--title', 'MobileNet v1 0.25, 96x96 gray']
    for line in NOTICE:
        args += ['--notice', line]
    args += ['--test-int8', 'person=' + os.path.join(pictures, 'person.bmp'),
             '--test-int8', 'no_person_as_fed_by_tflm=' + os.path.join(pictures, 'no_person.bmp'),
             '--test', 'giraffe=' + os.path.join(pictures, 'no_person.bmp')]
    if len(argv) == 4:
        args += ['--dump', argv[3]]

    return convert_tflite.main(args)


if __name__ == '__main__':
    sys.exit(main(sys.argv))
