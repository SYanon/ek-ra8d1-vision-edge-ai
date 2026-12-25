# Model tools

The two networks are already in the repository as generated C files, so nothing in this folder is needed
to build the firmware. Use it to see how the models were made, to repeat the steps, or to bring in a
model of your own.

| Generated file | Made by |
|---|---|
| `apps/person_detect/model_person.c` and `.h` | `make_person_model.py` from the TensorFlow Lite model file |
| `apps/digit_touch/model_digits.c` and `.h` | `mnist_train.c`, then `quantize_digits.py` |

Everything here runs with Python 3 and a C compiler. No TensorFlow, no NumPy, no other package.

| File | Purpose |
|---|---|
| `tflite_reader.py` | Reads the tables of a `.tflite` file that a simple CNN uses. The file format is FlatBuffers, decoded here by hand |
| `nn_reference.py` | The layer arithmetic in plain Python integers. This is the specification that `common/nn/nn.c` is tested against |
| `nn_emit.py` | Writes a model as C tables, with test inputs and the outputs they must produce |
| `bmp.py` | Reads 8 bit gray BMP pictures |
| `convert_tflite.py` | Converts an int8 TensorFlow Lite CNN into C tables |
| `make_person_model.py` | `convert_tflite.py` with the arguments of the person detection model |
| `mnist_unpack.py` | Unpacks the four MNIST files |
| `mnist_train.c` | Trains the digit network in floating point |
| `quantize_digits.py` | Turns the trained float network into an 8 bit model |
| `eval_digits.c` | Measures the accuracy of the 8 bit model with the engine of the firmware |
| `tflm_compare/` | Runs the person detection model with TensorFlow Lite Micro itself and compares every layer with the engine. It has a README of its own |

The commands below are written for a Unix shell (Linux, macOS, WSL or Git Bash on Windows) and are run
from the root of the repository. On Windows without such a shell, `python3` is usually `python`, and the
two C programs need a compiler such as the one in WSL.

## Person detection model

```bash
git clone https://github.com/tensorflow/tflite-micro
```

```bash
python3 ml/make_person_model.py tflite-micro
```

The script prints the layer list and then the results of the three stored test inputs.

```
total 7157888 MACs, working memory 73728 bytes
input scale 0.00784314 zero -1, output scale 0.0125188 zero -1, SOFTMAX left to the application
test person       -> [-112, 110]
test no_person_as_fed_by_tflm -> [38, -39]
test giraffe      -> [56, -55]
wrote model_person.c and .h to .../apps/person_detect: 29 layers, 238570 bytes of parameters
```

The two numbers are the outputs for "no person" and "person" in front of the softmax.

### The three test inputs

The example of TensorFlow Lite Micro comes with two pictures, `person.bmp` and `no_person.bmp`. Its test
copies the pixel bytes of both files into the input of the network unchanged. The two files are not
stored the same way, though.

| File | Content of the bytes | Fed unchanged, the network sees |
|---|---|---|
| `person.bmp` | Already the int8 input values (gray value minus 128, stored as a byte) | A natural picture of a person |
| `no_person.bmp` | Ordinary gray values 0 to 255 | A picture with the dark and the bright half of the brightness range swapped |

For this reason the model file here stores three inputs.

| Number | Input | Outputs | Used for |
|---|---|---|---|
| 0 | `person.bmp` as the example feeds it | -112, 110 | Self-test and stored picture 1 of the application |
| 1 | `no_person.bmp` as the example feeds it | 38, -39 | Self-test only. It ties the engine to the reference implementation |
| 2 | `no_person.bmp` as a natural picture, input = gray value minus 128 | 56, -55 | Self-test and stored picture 2 of the application (a giraffe) |

### What the converter does with a model

1. Reads tensors, operators and their options from the `.tflite` file.
2. Checks that the model is a straight chain of supported layers. These are CONV_2D, DEPTHWISE_CONV_2D,
   AVERAGE_POOL_2D, MAX_POOL_2D and FULLY_CONNECTED, all int8 with one scale per output channel. RESHAPE
   is dropped and a final SOFTMAX is left to the application.
3. Turns each channel scale into a 31 bit multiplier and a shift, the same way TensorFlow Lite does.
4. Stores a depthwise convolution on a single input channel as an ordinary convolution. The first layer of
   the person model is of this kind.
5. For 1 x 1 convolutions and dense layers, adds a second bias with the input offset folded in.
6. Runs the test inputs through `nn_reference.py` and stores inputs and outputs in the C file.

To convert another model, call `convert_tflite.py` directly. Its options are listed at the top of the
file.

## Digit model

The data set is cloned from a mirror of the original four files.

```bash
git clone https://github.com/fgnt/mnist
```

```bash
python3 ml/mnist_unpack.py mnist mnist_data
```

Train. Twelve passes over the 60,000 training pictures take about a minute on a current PC.

```bash
cc -O3 -o mnist_train ml/mnist_train.c -lm
```

```bash
./mnist_train mnist_data digits_float.txt 12
```

Quantise, then measure the 8 bit model with the engine of the firmware.

```bash
python3 ml/quantize_digits.py digits_float.txt mnist_data apps/digit_touch
```

```bash
cc -O2 -DHOST_MVE_EMULATION -Icommon -Iapps/digit_touch -o eval_digits ml/eval_digits.c common/nn/nn.c apps/digit_touch/model_digits.c
```

```bash
./eval_digits mnist_data
```

The last command printed this for the model in the repository.

```
8 bit model: 9900 of 10000 test pictures right = 99.00 % (float model: 99.04 %)
errors per digit: 0:3 1:9 2:12 3:5 4:4 5:6 6:19 7:8 8:12 9:22
scalar and Helium kernels differ on 0 pictures
```

Run the quantisation once more with the measured number, so that the firmware can show it.

```bash
python3 ml/quantize_digits.py digits_float.txt mnist_data apps/digit_touch --int8-accuracy 99.00
```

A new training run will not give exactly the same weights on every PC. Floating point results depend a
little on compiler and processor. Expect a test accuracy close to 99 %.

### How the training works

| Topic | Detail |
|---|---|
| Network | Two 3 x 3 convolutions with 12 and 24 filters, each with ReLU and 2 x 2 max pooling, then a dense layer with 10 outputs |
| Loss | Cross entropy on the softmax of the outputs |
| Optimiser | Stochastic gradient descent with momentum 0.9, 32 pictures per step |
| Learning rate | 0.02, reduced by the factor 0.35 after each third of the run |
| Start values | Random, scaled with the number of inputs of each layer (He initialisation) |
| Augmentation | Every picture is shifted, rotated, scaled, sheared and made thicker or thinner at random |
| Value ranges | After training, the largest activations of each layer are measured on 10,000 training pictures, half of them distorted, and stored with the weights. The quantisation needs them |

### How the quantisation works

A real value `r` is stored as an 8 bit number `q` with `r = scale * (q - zero_point)`.

| Part | Rule |
|---|---|
| Input picture | Gray value 0 to 255 means 0 to 1. `q = gray - 128`, scale 1/255, zero point -128 |
| Activations after ReLU | Range 0 to the measured maximum. Zero point -128, scale = maximum / 255 |
| Weights | One scale per output channel, zero point 0, scale = largest absolute weight / 127 |
| Bias | 32 bit, scale = input scale times weight scale, so it adds directly to the sum of products |
| Rescaling | The factor input scale times weight scale divided by output scale, stored as a 31 bit multiplier and a shift |

## Checking an engine against the reference

`nn_reference.py` computes every layer with Python integers, which cannot overflow and are easy to read.
The stored outputs in the model files come from it. The firmware compares itself with them at start-up,
and the PC tests in `host/tests/test_nn.c` do the same.

`make_person_model.py` has the option `--dump FOLDER`. It writes the output of every layer for every test
input into the folder, as the Python reference computes them.

The comparison with TensorFlow Lite Micro itself is in [tflm_compare](tflm_compare/README.md). One
command builds TensorFlow Lite Micro from its sources, runs the model in it and compares all 231,810
layer outputs per input with the engine. The result is in `docs/07_verification.md`.

## Credits

The person detection model and its example pictures belong to the TensorFlow Lite Micro project (Apache
License 2.0). MNIST is the work of Yann LeCun, Corinna Cortes and Christopher J. C. Burges. See
`LICENSES/NOTICE.md`.
