# Third-party material

Most of this repository is original work. The parts below come from other projects or are derived from
them. Each keeps its own licence. The licence texts are in this folder.

| Material | Where it is here | Origin | Licence |
|---|---|---|---|
| Set-up commands for the ILI9806E display panel | `common/board/lcd_init_table.h` | Renesas FSP example projects, tag `v6.3.0.example.1`, `mipi_dsi/mipi_dsi_ek_ra8d1_ep` | BSD-3-Clause, `BSD-3-Clause-Renesas.txt` |
| Register settings for the OV3640 camera sensor | `common/board/ov3640_tables.h` | Renesas FSP example projects, same tag, `ceu/ceu_ek_ra8d1_ep` | BSD-3-Clause, `BSD-3-Clause-Renesas.txt` |
| e2 studio project files, linker script stubs and the FSP configuration | `e2studio/template/`, and from there every folder in `projects/` | Derived from the Renesas FSP example projects `glcdc/glcdc_ek_ra8d1_ep` and `_quickstart/quickstart_ek_ra8d1_ep`, same tag, by `tools/make_template.py` and `tools/gen_config.py` | BSD-3-Clause, `BSD-3-Clause-Renesas.txt` |
| Glyphs of the Spleen bitmap font | `common/gfx/font_data.c` | Spleen by Frederic Cambus, github.com/fcambus/spleen | BSD-2-Clause, `BSD-2-Clause-Spleen.txt` |
| Weights of the person detection model and the stored test inputs made from two example pictures | `apps/person_detect/model_person.c` | TensorFlow Lite Micro, github.com/tensorflow/tflite-micro, `tensorflow/lite/micro/models/person_detect.tflite` and `tensorflow/lite/micro/examples/person_detection/testdata` | Apache-2.0, `Apache-2.0.txt`. Copyright The TensorFlow Authors |
| Ten 28 x 28 pictures of handwritten digits, stored as test inputs | `apps/digit_touch/model_digits.c` | Test set of the MNIST database by Yann LeCun, Corinna Cortes and Christopher J. C. Burges | See the note below |

The Renesas Flexible Software Package itself (the folders `ra`, `ra_gen` and `ra_cfg` of a built project)
is not part of this repository. e2 studio generates it from the FSP installed on the PC.

The source code of TensorFlow Lite Micro and of FlatBuffers is not part of this repository either. The PC
check in `ml/tflm_compare` builds both from clones that you make yourself. Both are under the Apache-2.0
licence.

## Changes made to third-party material

1. The display and sensor tables are the values of the Renesas examples in another C layout. The scripts
   `tools/gen_tables.py` and `tools/gen_fonts.py` document the conversion.
2. The FSP configuration is the Renesas quickstart configuration with everything removed that these
   projects do not use (FreeRTOS, networking, cryptography, the 2D graphics accelerator and so on) and
   with the names of the module instances changed.
3. The person detection model is unchanged in its numbers. `ml/convert_tflite.py` rewrites it from the
   TensorFlow Lite file format into C arrays, stores the first layer in the layout of an ordinary
   convolution and adds a precomputed bias for the 1 x 1 layers.

## MNIST

The digit recogniser was trained on the MNIST database with `ml/mnist_train.c`. The database itself is
not included. The repository contains the trained weights and ten pictures from the test set, which the
firmware uses to test itself. MNIST is widely redistributed under the Creative Commons Attribution-Share
Alike 3.0 licence. Check the terms that apply to you before you publish work derived from it.

## Original code

The original code and documents are under the MIT licence, copyright 2026 SYanon. The text is in
`MIT.txt` in this folder and in the file `LICENSE` at the top of the repository. It does not cover the
third-party material listed above, which keeps its own terms.
