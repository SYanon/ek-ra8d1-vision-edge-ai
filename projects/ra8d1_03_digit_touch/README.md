# ra8d1_03_digit_touch

Draw a digit on the touch panel of the EK-RA8D1 and a small convolutional network names it while the
finger still moves. Everything behind it is in this repository. The network was trained by a C program
written for this project, quantised to 8 bit by a Python script without any machine learning package, and
runs on the same inference engine as the person detector.

This project needs the LCD board only. The camera is not used.

![Two drawn digits and a stored MNIST digit](images/screens.png)

The pictures are renders from the PC simulator of this repository, not photos of the board. The digits
on the left and in the middle were drawn by a script with a simulated finger. The recognition results are
real results of the engine. Every time in the pictures is a placeholder. The program has run on a real
board and recognises digits drawn by finger. The measured times are below and in
`docs/08_board_results.md` ([link](../../docs/08_board_results.md)).

## What it does

| Stage | Detail |
|---|---|
| Drawing | The finger positions on the 448 x 448 canvas are kept as lines, up to 1500 points |
| Network input | The lines are drawn again as a 28 x 28 gray picture in the style of the MNIST data set, shown on the screen as "network input" |
| Network | Two 3 x 3 convolutions with 12 and 24 filters, each followed by 2 x 2 max pooling, and one dense layer with 10 outputs. 8746 parameters, 392,640 multiply-accumulate operations |
| Output | Ten probabilities, shown as bars. The largest one is the answer. It is green above 60 % and amber below |

The answer follows the drawing, because the network runs again whenever the finger has moved. A touch
after a pause of 1.5 seconds starts a new digit, so there is no need to press CLEAR every time.

## Program flow

```mermaid
flowchart TD
    A["Start<br/>display, touch"] --> T["Self-test<br/>10 stored digits, both kernel sets"]
    T --> L["app_step"]
    L --> K["Read touch, keys, S1 and S2"]
    K --> F{"Finger on the canvas?"}
    F -- "yes" --> P{"New touch after<br/>a 1.5 s pause?"}
    P -- "yes" --> C["Clear the canvas"]
    P -- "no" --> ADD["Add point to the stroke"]
    C --> ADD
    F -- "just lifted" --> REP["Print the result<br/>on the console"]
    F -- "no" --> DRAW["Draw canvas, bars and times"]
    ADD --> CH{"Drawing changed?"}
    CH -- "yes" --> R["strokes_render<br/>28 x 28 picture"]
    R --> N["classify"]
    N --> DRAW
    CH -- "no" --> DRAW
    REP --> DRAW
    DRAW --> E["lcd_present"]
    E --> L
```

## The network

```mermaid
flowchart LR
    ST["Finger path<br/>448 x 448 canvas"] --> IM["28 x 28 gray<br/>centred"]
    IM --> C1["Conv 3 x 3<br/>26 x 26 x 12"]
    C1 --> P1["Max pool<br/>13 x 13 x 12"]
    P1 --> C2["Conv 3 x 3<br/>11 x 11 x 24"]
    C2 --> P2["Max pool<br/>5 x 5 x 24"]
    P2 --> DE["Dense<br/>10 outputs"]
    DE --> SM["Softmax<br/>digit and probability"]
```

## What you need

1. EK-RA8D1 with the MIPI LCD board on J58.
2. SW1-7 (SDRAM) ON. The frame buffers of the display are in the SDRAM.
3. A micro USB cable on the debug USB port.
4. A kit that passes the display and touch checks of `ra8d1_00_bringup`.

If the touch panel does not answer, the project shows the ten stored MNIST digits one after the other
with button S2. That is enough to check the network and to measure its speed.

## Build and run

The steps are described in `docs/02_build_and_debug_windows.md`
([link](../../docs/02_build_and_debug_windows.md)). Import the project, press **Generate Project
Content** in `configuration.xml`, build, start the debug configuration `ra8d1_03_digit_touch Debug_Flat`
and press **Resume** twice.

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
    GCC --> ELF["Debug/ra8d1_03_digit_touch.elf and .hex"]
    ELF --> JL["J-Link on DEBUG1"]
    JL --> MCU["RA8D1 code flash<br/>0x02000000"]
    MCU --> COM["JLink CDC UART Port<br/>115200 8N1"]
```

**In the IDE.** Build with the hammer button. Start **Run > Debug Configurations >
ra8d1_03_digit_touch Debug_Flat** and press **Resume** (F8) twice.

**On the command line.** Build without opening the IDE window, from the folder that contains the project.

```bat
e2studioc.exe -nosplash -application org.eclipse.cdt.managedbuilder.core.headlessbuild ^
  -data C:\ws\ra8d1 -import "%CD%\ra8d1_03_digit_touch" -cleanBuild ra8d1_03_digit_touch/Debug
```

Then put these lines into a file `flash.jlink` and run
`JLink.exe -device R7FA8D1BH -if SWD -speed 4000 -CommandFile flash.jlink`.

```
connect
r
loadfile ra8d1_03_digit_touch\Debug\ra8d1_03_digit_touch.hex
r
g
exit
```

**In the serial monitor.** Send plain text, one lowercase character at a time. Hex and binary are not
needed, and any line ending works. Send `d` to step through the stored digits, `c` to clear and `h` to switch the kernels.

The full guide with the VS Code steps is `docs/02_build_and_debug_windows.md`
([link](../../docs/02_build_and_debug_windows.md)).

## Controls

| Input | Action |
|---|---|
| Finger on the canvas | Draw. Several strokes are fine |
| CLEAR or button S1 or key `c` | Empty the canvas |
| HELIUM or key `h` | Switch between the Helium and the scalar kernels |
| STORED or button S2 or key `d` | Show the next of ten stored pictures from the MNIST test set |

| LED | Meaning |
|---|---|
| Green | The network is confident (above 60 %) |
| Blue | A finger is on the panel |

Tips for drawing. Size and position on the canvas do not matter, the picture is normalised. Shape does
matter. The network learnt from handwriting of the MNIST collection, where a one is a single stroke and a
seven has no bar through the middle.

## What the console should show

Text as on the board. The times are from the test board, the build date will differ.

```
==== EK-RA8D1 touch digit recogniser ====
FSP 6.3.0, CPU 480 MHz, built Dec 24 2026 18:43:07
Model: digit CNN 12-24-10, 28x28 gray, 9154 bytes of parameters, 392640 multiply-adds
Engine self-test on 10 stored digits: scalar OK, Helium OK
One inference: scalar 4728 us, Helium 5262 us
Keys: c clear, h Helium on/off, d next stored digit
Recognised: 7  (95.1 %, 5260 us)
Recognised: 2  (96.4 %, 5279 us)
Stored MNIST digit: 0  (99.9 %, 5271 us)
Stored MNIST digit: 1  (100.0 %, 5271 us)
```

## The network and how it was made

| Layer | Output | Parameters |
|---|---|---|
| Convolution 3 x 3, 12 filters, ReLU | 26 x 26 x 12 | 120 |
| Max pooling 2 x 2 | 13 x 13 x 12 | |
| Convolution 3 x 3, 24 filters, ReLU | 11 x 11 x 24 | 2616 |
| Max pooling 2 x 2 | 5 x 5 x 24 | |
| Dense | 10 | 6010 |

| Step | Tool | Result |
|---|---|---|
| Training in 32 bit floating point | `ml/mnist_train.c`, one C file with forward pass, backward pass and data augmentation | 99.04 % on the 10,000 MNIST test pictures after 12 passes over the training set |
| Quantisation to 8 bit | `ml/quantize_digits.py` | 9154 bytes of parameters in flash |
| Test of the 8 bit network | `ml/eval_digits.c`, which runs the firmware's own engine on a PC | 99.00 %, that is 9900 of 10,000. Scalar and Helium kernels differ on none of them |

Every training picture is shifted, rotated, scaled, sheared and made thicker or thinner at random. Finger
drawings differ from scanned handwriting, and this makes the network less sensitive to such differences.

The commands to repeat all three steps are in `ml/README.md` of the repository
([link](../../ml/README.md)).

## From finger path to network input

A drawing on the panel is several hundred pixels large and can sit anywhere. Scaling it down as a
picture would give thin broken lines. `strokes_render` in `src/app/strokes.c` therefore keeps the finger
path as lines and draws it again at 28 x 28.

1. The bounding box of the path is scaled so that its longer side becomes 18 pixels.
2. Every line segment is drawn with a soft pen. The ink is full up to 0.6 pixels from the line and fades
   to nothing at 1.6 pixels. With that the digit covers about 20 pixels, as in MNIST.
3. The centre of mass of the ink is computed and the digit is drawn a second time, shifted so that the
   centre of mass lies in the middle of the picture. MNIST pictures are centred the same way.

## Measurements on the board

| Measurement | Where | Value |
|---|---|---|
| One inference, scalar kernels | Console line "One inference" or screen line "Scalar / Helium" | 4.73 ms |
| One inference, Helium kernels | Same | 5.26 ms |
| Digits recognised out of 10, each drawn once by hand | Screen | Not counted |
| Digits that are confused most often | Screen | Not recorded |

In the PC simulator a script draws the ten digits as simple line figures and all ten are recognised. That
shows the path from touch points to the answer works. On the board, finger drawings were recognised with
85 to 100 % probability in the recorded session. A recognition rate was not measured.

**Helium is slower here.** The vector version needs about 11 % more time than plain C. The likely cause is
that `conv_helium` handles one kernel row at a time. The first layer has one input channel, so a row has
three values and fills three of eight lanes. This comes from reading the code and has not been profiled.
The person detector gains a factor of 3.26 with the same engine, because most of its work is in 1 x 1
layers with long rows.

## How it works

| Topic | Where to read |
|---|---|
| Collecting the finger path, starting a new digit after a pause | `app_step` in `src/app/app.c` |
| Drawing the path as a 28 x 28 picture | `src/app/strokes.c` |
| Inference and softmax | `classify` in `src/app/app.c`, `nn_run` and `nn_softmax` in `src/nn/nn.c` |
| The model as C tables with ten test pictures | `src/app/model_digits.c`, generated by `ml/quantize_digits.py` |
| Self-test | `nn_selftest` in `src/nn/nn.c`. Ten stored digits, scalar and Helium, compared with stored outputs |

## What I learnt here

1. A complete training program for a small CNN fits into one C file. Writing the backward pass by hand
   shows what a framework does.
2. Post-training quantisation cost 0.04 percentage points here, measured with the engine that runs on
   the board.
3. The preprocessing has to produce what the network saw in training. Drawing the finger path again at
   the small size works far better than shrinking a picture of it.
4. Training with distorted pictures is the cheap way to prepare a network for input that differs from
   the data set.
5. One engine and one model format serve two very different networks. The second application needed no
   new code in the engine.

The complete list with explanations is `docs/04_lessons_learnt.md`.

## Ideas for extensions

1. Collect your own finger drawings over the serial console and add them to the training set.
2. Recognise letters with the EMNIST data set.
3. Several digits side by side, split by the gaps between strokes.
4. Train with quantisation in the loop and compare with post-training quantisation.
5. A Helium kernel that computes several output pixels at once, for layers with few input channels.

## Credits

The network was trained on the MNIST database of handwritten digits by Yann LeCun, Corinna Cortes and
Christopher J. C. Burges. Ten pictures from its test set are stored in the firmware as test inputs. See
`LICENSES/NOTICE.md`.
