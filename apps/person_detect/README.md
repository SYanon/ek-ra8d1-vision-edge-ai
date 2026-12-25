# ra8d1_02_person_detect

Is there a person in front of the camera? A convolutional network with 7 million multiply-accumulate
operations runs on every camera frame on the Cortex-M85 of the EK-RA8D1. The inference engine is written
from scratch in this repository, with plain C kernels and with Arm Helium kernels, and it proves on the
chip at every start that both give the reference results.

![Person, no person and a stored test picture](images/screens.png)

The pictures are renders from the PC simulator of this repository, not photos of the board. The left and
the middle screen show the two example pictures of TensorFlow Lite Micro placed in front of the simulated
camera. Probabilities and network outputs are real results of the engine. Every time and rate in the
pictures is a placeholder. The program has run on a real board, where one inference takes 26.5 ms with
Helium and 86.3 ms without. All results are in `docs/08_board_results.md` ([link](../../docs/08_board_results.md)).

## What it does

| Stage | Detail |
|---|---|
| Camera | OV3640, 640 x 480 pixels, YCbCr 4:2:2 |
| Input of the network | The centre 480 x 480 pixels, brightness only, each 5 x 5 block averaged to one pixel. That gives 96 x 96 gray values, shown on the screen as "network input" |
| Network | MobileNet v1 with width 0.25, 8 bit quantised, 29 layers, 238,570 bytes of parameters in flash, 7,157,888 multiply-accumulate operations per picture |
| Working memory | 73,728 bytes of internal RAM, two halves that take turns as input and output of a layer |
| Output | Two numbers, "no person" and "person". A softmax turns them into a probability |
| Decision | The probability is smoothed over a few frames. PERSON appears above 60 % and disappears below 40 % |

The network is the person detection example model of TensorFlow Lite Micro. It was trained by its authors
on the Visual Wake Words data set. Only the weights are taken from there. The code that runs them is
`src/nn/nn.c`, about 700 lines of C.

The screen shows the camera picture with the square the network looks at, the result, the outputs of the
last frame, the inference time with the current kernels, the time of the scalar and the Helium version
measured at start-up, and a bar chart with the time of every layer.

## Program flow

```mermaid
flowchart TD
    A["Start<br/>display, touch, camera"] --> T["Self-test<br/>3 stored inputs, both kernel sets"]
    T --> U{"Helium exact?"}
    U -- "yes" --> H["Use Helium"]
    U -- "no" --> S["Use scalar"]
    H --> L["app_step"]
    S --> L
    L --> K["Read touch, keys, S1 and S2"]
    K --> Q{"Source"}
    Q -- "camera, new frame" --> C["Centre 480 x 480<br/>5 x 5 blocks to 96 x 96"]
    Q -- "stored picture,<br/>every 250 ms" --> P["Stored 96 x 96 input"]
    Q -- "nothing new" --> D["Draw picture, result,<br/>numbers and layer chart"]
    C --> R["run_network"]
    P --> R
    R --> D
    D --> E["lcd_present"]
    E --> L
```

## From picture to decision

```mermaid
flowchart LR
    IN["96 x 96 gray<br/>pixel minus 128"] --> L0["Convolution 3 x 3<br/>48 x 48 x 8"]
    L0 --> BL["13 blocks<br/>depthwise and 1 x 1"]
    BL --> AP["Average pooling<br/>1 x 1 x 256"]
    AP --> FC["1 x 1 convolution<br/>2 outputs"]
    FC --> SM["Softmax"]
    SM --> FI["Smoothing<br/>one third per frame"]
    FI --> DE{"Threshold"}
    DE -- "above 60 %" --> YES["PERSON<br/>green LED on"]
    DE -- "below 40 %" --> NO["no person<br/>green LED off"]
    DE -- "between" --> KEEP["keep last decision"]
```

## What you need

1. EK-RA8D1 with the MIPI LCD board on J58 and the camera board on J59.
2. SW1-3 (CAMERA) ON and SW1-7 (SDRAM) ON, all other positions OFF.
3. A micro USB cable on the debug USB port.
4. A kit that passes `ra8d1_00_bringup`. Run that project first.

Without the camera board the project still runs. It then classifies the two stored pictures, which is
enough to measure the inference time.

## Build and run

The steps are described in `docs/02_build_and_debug_windows.md`
([link](../../docs/02_build_and_debug_windows.md)). Import the project, press **Generate Project
Content** in `configuration.xml`, build, start the debug configuration
`ra8d1_02_person_detect Debug_Flat` and press **Resume** twice.

## Tools and commands used on the test board

| Step | Tool |
|---|---|
| Configure and generate | e2 studio 2025-12 with FSP 6.3.0 |
| Compile | GNU Arm 13.2.1.arm-13-7, Debug configuration, `-O2` |
| Download | SEGGER J-Link through the DEBUG1 port, device `R7FA8D1BH`, interface SWD |
| Console | VS Code Serial Monitor or Tera Term, 115200 baud, 8 data bits, no parity, 1 stop bit |

```mermaid
flowchart LR
    CFG["configuration.xml"] --> GEN["FSP 6.3.0 generator<br/>ra, ra_gen, ra_cfg"]
    SRC["src"] --> GCC["GCC 13.2.1"]
    GEN --> GCC
    GCC --> ELF["Debug/ra8d1_02_person_detect.elf and .hex"]
    ELF --> JL["J-Link on DEBUG1"]
    JL --> MCU["RA8D1 code flash<br/>0x02000000"]
    MCU --> COM["JLink CDC UART Port<br/>115200 8N1"]
```

**In the IDE.** Build with the hammer button. Start **Run > Debug Configurations >
ra8d1_02_person_detect Debug_Flat** and press **Resume** (F8) twice.

**On the command line.** Build without opening the IDE window, from the folder that contains the project.

```bat
e2studioc.exe -nosplash -application org.eclipse.cdt.managedbuilder.core.headlessbuild ^
  -data C:\ws\ra8d1 -import "%CD%\ra8d1_02_person_detect" -cleanBuild ra8d1_02_person_detect/Debug
```

Then put these lines into a file `flash.jlink` and run
`JLink.exe -device R7FA8D1BH -if SWD -speed 4000 -CommandFile flash.jlink`.

```
connect
r
loadfile ra8d1_02_person_detect\Debug\ra8d1_02_person_detect.hex
r
g
exit
```

**In the serial monitor.** Send plain text, one lowercase character at a time. Hex and binary are not
needed, and any line ending works. Send `s` to step through camera and stored pictures and `p` to print the time of every layer.

The full guide with the VS Code steps is `docs/02_build_and_debug_windows.md`
([link](../../docs/02_build_and_debug_windows.md)).

## Controls

| Input | Action |
|---|---|
| HELIUM or button S1 or key `h` | Switch between the Helium and the scalar kernels |
| SOURCE or button S2 or key `s` | Camera, stored picture 1 (a person), stored picture 2 (a giraffe), camera again |
| MIRROR or key `m` | Flip the picture left to right |
| PROFILE or key `p` | Print the time of every layer on the console |

| LED | Meaning |
|---|---|
| Green | A person is detected |

Tips for the first try. Stand one to two metres away so that head and shoulders fill a good part of the
square. The network sees a small gray picture, so strong backlight from a window makes it harder.

## What the console should show

Output of the PC simulator with the times left out. On the board the second line names the FSP version.

```
==== EK-RA8D1 person detector ====
FSP 6.3.0, CPU 480 MHz, built Dec 23 2026 02:49:26
Model: MobileNet v1 0.25, 96x96 gray, 29 layers, 238570 bytes of parameters, 7157888 multiply-adds
Engine self-test: scalar OK, Helium OK
One inference: scalar ... us, Helium ... us
Keys: h Helium on/off, s source, m mirror, p layer profile
Source: test picture 1
PERSON  (94.2 %, outputs -112 / 110, ... us)
Source: test picture 2
no person  (19.9 %, outputs 56 / -55, ... us)
```

The two result lines for the stored pictures must show exactly these outputs (-112 / 110 and 56 / -55)
on the board as well, with both kinds of kernels. They are integer results and do not depend on the
hardware.

The key `p` prints one line per layer.

```
Layer profile, Helium kernels
 #  type       output       us
 0  conv       48x48x8       ...
 1  depthwise  48x48x8       ...
 2  conv 1x1   48x48x16      ...
 ...
27  avg pool    1x 1x256     ...
28  conv 1x1    1x 1x2       ...
total ... us
```

## Measurements on the board

| Measurement | Where | Value |
|---|---|---|
| One inference, scalar kernels | Console line "One inference" or screen line "Scalar / Helium" | 86.3 ms |
| One inference, Helium kernels | Same | 26.5 ms |
| Helium speed-up | Screen | 3.26 |
| Inferences per second with the camera | Screen line "Rate" | 7.4, limited by the camera at about 7.5 frames per second |
| Slowest layer and its share of the total | Key `p` | Layer 0, 6.1 ms, 23 % |
| Time of the 13 depthwise layers together | Key `p` | 8.8 ms, 33 % |
| Time of the 14 layers of type 1 x 1 together | Key `p` | 11.5 ms, 44 % |

The 1 x 1 layers hold most of the arithmetic of a MobileNet, so I expect them to dominate the scalar
profile and to gain most from Helium. The layer times above are with Helium kernels. A scalar profile was
not recorded, so this expectation is still open.

The values were read from the variables of the running program through the debugger, three times with the
same result within 0.1 ms.

## How the engine works

Every layer with weights computes, for each output value,

```
acc    = bias + sum over the kernel of (input + input_offset) * weight      32 bit integer
scaled = round(acc * multiplier / 2^31 * 2^shift)                           back to the 8 bit scale
output = clamp(scaled + output_offset, minimum, maximum)
```

| Topic | Where to read |
|---|---|
| Layer table and model structure | `src/nn/nn.h` |
| Scalar kernels, the specification of the arithmetic | `conv_scalar`, `depthwise_scalar`, `requantize` in `src/nn/nn.c` |
| Helium kernel for 1 x 1 convolutions | `pointwise_helium`. The sum of products of 16 input values and 16 weights is one instruction, `vmladavaq_s8`. Four output channels share each load of the input |
| Helium kernel for the ordinary convolution of the first layer | `conv_helium`. Eight values at a time, widened to 16 bit so that the input offset can be added |
| Helium kernel for depthwise convolutions | `depthwise_helium`. Four channels at a time in 32 bit lanes |
| Requantisation of four values at once | `requantize_store_4`. `vqrdmulhq_s32` is the rounding doubling high multiply of the reference arithmetic |
| Self-test | `nn_selftest`. Three stored inputs, scalar and Helium, compared with stored outputs |
| Camera frame to network input | `input_from_camera` in `src/app/app.c` and `vis_yuv_to_gray_blocks` in `src/vision/convert.c` |
| The model as C tables | `src/app/model_person.c`, generated by `ml/convert_tflite.py` |

One detail carries most of the Helium gain in the 1 x 1 layers. The input offset is a constant, so
`sum((x + offset) * w)` equals `sum(x * w) + offset * sum(w)`. The second term is computed when the model
is converted and stored as a second bias. The inner loop then multiplies raw 8 bit values and needs no
widening.

## How I know the numbers are right

| Check | Result |
|---|---|
| C engine against a Python reference written first (`ml/nn_reference.py`) | Identical outputs for the stored inputs |
| C engine, scalar and Helium, against TensorFlow Lite Micro built on a PC with `TFLITE_SINGLE_ROUNDING=0` | All 231,810 values of all 29 layers identical, for each of the three stored inputs |
| Scalar against Helium kernels on 1200 random layers | Identical, including a guard byte behind every output |
| Self-test at every start of the firmware | Shown on the screen and on the console |

The Helium kernels in these PC checks run through C models of the intrinsics. The self-test on the board
is the check of the real instructions.

Current TensorFlow Lite Micro uses a simpler rounding by default (single rounding). Against that build
about one value in six differs, by at most 8 counts, and the final scores of the three stored inputs
differ by at most 2 counts of 256. The decision is the same. Details are in
`docs/07_verification.md` ([link](../../docs/07_verification.md)).

## What I learnt here

1. A quantised network is integer arithmetic with exact rules. Two rounding steps with different tie
   rules decide whether the result matches the reference bit for bit.
2. "Bit exact with the reference" only means something together with the build options of the reference.
3. Folding the input offset into the bias turns the 1 x 1 inner loop into a plain 8 bit dot product.
4. Test data has to be looked at. The two example pictures of the reference project are stored in two
   different encodings, and feeding one of them the wrong way gives a wrong answer that looks plausible.
5. A model should carry its own test vectors. The firmware can then show on the real chip that the
   vector code is exact before it uses it.

The complete list with explanations is `docs/04_lessons_learnt.md`.

## Ideas for extensions

1. Single rounding as a second mode of the engine, checked against the default build of TensorFlow Lite
   Micro.
2. Helium versions of the average pooling and of the 5 x 5 block averaging that builds the network
   input.
3. Run the network on a moving window to find where the person is.
4. Log the detections with a time stamp to the console in a format a PC script can plot.

## Credits

The model weights and the two test pictures come from TensorFlow Lite Micro (Apache License 2.0,
copyright The TensorFlow Authors). See `LICENSES/NOTICE.md`.
