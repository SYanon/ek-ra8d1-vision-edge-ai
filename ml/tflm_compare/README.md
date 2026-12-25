# Comparing the engine with TensorFlow Lite Micro

This folder holds a PC check that answers one question. Does the inference engine in `common/nn` compute
the same numbers as TensorFlow Lite Micro for the person detection model, in every layer?

It does, for a TensorFlow Lite Micro build with double rounding. The result and its limits are in
[docs/07_verification.md](../../docs/07_verification.md). Nothing in this folder is part of the firmware.

## Files

| File | Purpose |
|---|---|
| `run.sh` | Does the whole comparison |
| `build.sh` | Builds the reference program twice from the TensorFlow Lite Micro sources, with single and with double rounding. Called by `run.sh` |
| `tflm_ref.cc` | The reference program. Runs one inference with TensorFlow Lite Micro and writes the output of every operator to a file |
| `compare.c` | Runs the engine of this repository layer by layer and compares every value with those files |

## What you need

A PC with bash, git, a C compiler and a C++17 compiler. The check was run on macOS with Apple clang 21.
On Linux it should work the same way. On Windows it needs WSL or a similar environment, and that has not
been tried.

Two clones are needed next to this repository or anywhere else.

```bash
git clone https://github.com/tensorflow/tflite-micro.git
```

```bash
git -C tflite-micro checkout 0afb6241d6e1e08e2f09efc4db2ba9eda538794c
```

```bash
git clone --branch v25.9.23 --depth 1 https://github.com/google/flatbuffers.git
```

The commit of TensorFlow Lite Micro is the one the stored model and the result below belong to. The tag
of flatbuffers is the version that commit asks for. Its generated header refuses any other version.

## Run

```bash
./run.sh PATH_TO_TFLITE_MICRO PATH_TO_FLATBUFFERS
```

The build takes about a minute or less. Everything it writes goes to the folder `out` next to the script.
A third argument names another folder.

## What happens

1. `build.sh` compiles 35 source files of TensorFlow Lite Micro and `tflm_ref.cc` into `tflm_ref_single`
   and `tflm_ref_double`. Only the reference kernels in plain C++ are used.
2. `compare inputs` writes the three test inputs that are stored in `model_person.c` to files, so the
   reference is fed the very bytes the firmware uses for its self-test.
3. Both reference programs run on each input and store the output of all 31 operators.
4. `compare check` runs the engine with the scalar kernels and with the Helium kernels, layer by layer,
   and compares all 231,810 values of the 29 layers in front of RESHAPE and SOFTMAX.

## How the reference outputs are captured

TensorFlow Lite Micro reuses the memory of a tensor as soon as no later operator needs it, so after a
normal run most intermediate results are gone. `tflm_ref` therefore runs the model three times.

| Run | Set-up | Used for |
|---|---|---|
| A | Normal interpreter | The final output |
| B | Normal interpreter with a hook that copies each operator output right after the operator returned | Cross-check |
| C | Interpreter that preserves all tensors | The files |

The program fails unless the final output of A, B and C is identical, every operator output of C equals
the copy that B took, and no two tensors of C overlap. It also finds out by experiment which rounding
the linked library uses, and compares that with the build flag.

## Expected output

```
== TensorFlow Lite Micro runs
  double  rounding, input 0: final output values (int8) : [-113, 113], overall: ALL CHECKS PASSED
  double  rounding, input 1: final output values (int8) : [57, -57], overall: ALL CHECKS PASSED
  double  rounding, input 2: final output values (int8) : [77, -77], overall: ALL CHECKS PASSED
  single  rounding, input 0: final output values (int8) : [-113, 113], overall: ALL CHECKS PASSED
  single  rounding, input 1: final output values (int8) : [59, -59], overall: ALL CHECKS PASSED
  single  rounding, input 2: final output values (int8) : [77, -77], overall: ALL CHECKS PASSED
== layer by layer
input 0
  scalar kernels against double rounding: 231810 values in 29 layers, 0 differ in 0 layers, largest difference 0
  Helium kernels against double rounding: 231810 values in 29 layers, 0 differ in 0 layers, largest difference 0
  scalar kernels against single rounding: 231810 values in 29 layers, 36737 differ in 29 layers, largest difference 8
  Helium kernels against single rounding: 231810 values in 29 layers, 36737 differ in 29 layers, largest difference 8
  person score: engine 94.2 %, double rounding build 94.1 % (softmax output 113)
  person score: engine 94.2 %, single rounding build 94.1 % (softmax output 113)
input 1
  scalar kernels against double rounding: 231810 values in 29 layers, 0 differ in 0 layers, largest difference 0
  Helium kernels against double rounding: 231810 values in 29 layers, 0 differ in 0 layers, largest difference 0
  scalar kernels against single rounding: 231810 values in 29 layers, 34319 differ in 29 layers, largest difference 8
  Helium kernels against single rounding: 231810 values in 29 layers, 34319 differ in 29 layers, largest difference 8
  person score: engine 27.6 %, double rounding build 27.7 % (softmax output -57)
  person score: engine 27.6 %, single rounding build 27.0 % (softmax output -59)
input 2
  scalar kernels against double rounding: 231810 values in 29 layers, 0 differ in 0 layers, largest difference 0
  Helium kernels against double rounding: 231810 values in 29 layers, 0 differ in 0 layers, largest difference 0
  scalar kernels against single rounding: 231810 values in 29 layers, 37605 differ in 28 layers, largest difference 8
  Helium kernels against single rounding: 231810 values in 29 layers, 37605 differ in 28 layers, largest difference 8
  person score: engine 19.9 %, double rounding build 19.9 % (softmax output -77)
  person score: engine 19.9 %, single rounding build 19.9 % (softmax output -77)
RESULT: bit exact with TensorFlow Lite Micro (double rounding) on every layer
```

The final output values of TensorFlow Lite Micro are those of its SOFTMAX operator, listed as "no person"
and "person". The engine stops one step earlier and the firmware computes the softmax in floating point,
so the person scores are close and not identical. The check allows half a percent.

## What the result means

- The engine implements double rounding, the original fixed point scheme of TensorFlow Lite. Against a
  reference built with `-DTFLITE_SINGLE_ROUNDING=0` every value of every layer is identical.
- The TensorFlow Lite Micro commit used here rounds once by default. Against that build about one value
  in six differs, by up to 8 counts, and the decision is the same for all three inputs.
- The Helium kernels run here through C models of the intrinsics (`common/util/mve_emu.h`). The real
  instructions are tested by the self-test of the firmware at every start on the board.
