# What has been verified and what has not

**All four projects have run on one EK-RA8D1.** The code was written without access to the board and
checked on a PC first. Sections 1 to 6 describe those checks as they were made before the first run.
Section 7 lists what the board session settled. The measurements are in
[08_board_results.md](08_board_results.md).

## Overview

| Area | Checked on a PC | Checked on the board |
|---|---|---|
| Application logic, screens, input handling | Yes, simulator scenarios | Yes, by use |
| Formatter, colour conversion, scaling, histogram functions | Yes, unit tests | By use only |
| Vision kernels, scalar | Yes, unit tests | Yes, compared with Helium at start |
| Vision and network kernels, Helium | Yes, through C models of the intrinsics | Yes, self-tests passed in all three projects that use them |
| Network arithmetic | Yes, against a Python reference and against TensorFlow Lite Micro | Yes, stored inputs give the stored outputs |
| Accuracy of the digit model | Yes, 10,000 test pictures | Ten stored pictures only |
| The projects compile and link for the RA8D1 | Yes, with FSP 6.5.0 and the compiler of FSP 6.3.0 | |
| The sources compile and link with the drivers of FSP 6.3.0 | Yes, with the generated files of the 6.5.0 build | |
| Content generation and build inside an installed FSP 6.3.0 | Yes, all four projects | These builds ran on the board |
| Board drivers for display, touch, camera, SDRAM | Review against the Renesas examples only | Yes, all of them work |
| Cache handling, interrupts, timing | No | By use only |
| Speed, frame rates, Helium gains | Not possible on a PC | Yes, see the results page |

## 1. Unit tests on the PC

Built with clang, the address sanitizer and the undefined behaviour sanitizer.

| Test | Checks | Failures |
|---|---|---|
| `test_fmt` | 50 | 0 |
| `test_vision` | 545 | 0 |
| `test_nn` | 4856 | 0 |

`test_nn` contains 1200 layers with random geometry, weights and scales. Each runs with the scalar and
with the Helium kernel and the outputs must be identical, including a guard byte behind the output.

To repeat, see [06_host_simulator.md](06_host_simulator.md).

```bash
cd host
```

```bash
make test
```

## 2. Applications in the simulator

Each application runs unchanged against a simulated board under a script that plays touch, buttons,
console keys and camera scenes.

| Scenario | Checks | Failures | Includes |
|---|---|---|---|
| `bringup` | 16 | 0 | All pages, memory test, camera test pattern, missing camera |
| `vision_lab` | 9 | 0 | All modes, Helium on and off, benchmark, missing camera |
| `person_detect` | 17 | 0 | Both example pictures in front of the simulated camera with both kinds of kernels, stored pictures, missing camera |
| `digit_touch` | 12 | 0 | Ten digits drawn with a simulated finger (10 of 10 recognised), ten stored MNIST digits |

```bash
make shots
```

## 3. Accuracy of the digit model

`ml/eval_digits.c` runs the engine and the model file of the firmware on the MNIST test set.

| Model | Right of 10,000 | Accuracy |
|---|---|---|
| Float network after training | 9904 | 99.04 % |
| 8 bit network, scalar kernels | 9900 | 99.00 % |
| 8 bit network, Helium kernels (C models) | 9900 | 99.00 %, the same answer on every picture |

Wrong answers per digit of the 8 bit network. 0: 3, 1: 9, 2: 12, 3: 5, 4: 4, 5: 6, 6: 19, 7: 8, 8: 12,
9: 22.

The commands are in [ml/README.md](../ml/README.md).

## 4. The inference engine against TensorFlow Lite Micro

The person detection model was run on a PC with TensorFlow Lite Micro itself, and the output of every
operator was compared with the output of the matching layer of the engine in `common/nn`.

| Item | Value |
|---|---|
| Reference | TensorFlow Lite Micro, commit `0afb6241d6e1e08e2f09efc4db2ba9eda538794c`, reference kernels in plain C++, built with clang |
| How the reference outputs were captured | Interpreter in "preserve all tensors" mode, so that no operator output is overwritten, cross-checked against a second run that copies each output right after its operator |
| Inputs | The three stored test inputs of `model_person.c`. They are byte for byte what the reference was fed |
| Compared | The outputs of all 29 layers, 231,810 values per input. These are all operators in front of RESHAPE and SOFTMAX |
| Engine versions compared | Python reference, C scalar kernels, C Helium kernels through the C models of the intrinsics |

| Reference build | Values that differ, input 0 | Input 1 | Input 2 | Largest difference |
|---|---|---|---|---|
| `TFLITE_SINGLE_ROUNDING=0` (double rounding) | 0 | 0 | 0 | 0 |
| Default of this commit (single rounding) | 36,737 | 34,319 | 37,605 | 8 |

The engine implements double rounding, the original fixed point scheme of TensorFlow Lite. Against a
reference built that way it is identical in every value of every layer.

The reference also confirms the final answers. Its last operator is a softmax in integer arithmetic with
256 steps. The engine stops one step earlier and the firmware computes the softmax in floating point from
the same two values, so the scores agree to the resolution of the reference.

| Input | Person score of the firmware | Softmax output of the reference, double rounding | As a score |
|---|---|---|---|
| 0, a person | 94.2 % | 113, which is 241 of 256 | 94.1 % |
| 1, no person | 27.6 % | -57, which is 71 of 256 | 27.7 % |
| 2, no person | 19.9 % | -77, which is 51 of 256 | 19.9 % |

Current TensorFlow Lite Micro uses single rounding unless told otherwise. That scheme rounds once where
double rounding rounds twice, so results differ by a few counts. For the three inputs here the final
scores differ by at most 2 of 256 between the two reference builds, and the decision is the same.

What this check does not cover. The comparison ran on a PC. The Helium kernels were executed through C
models of the intrinsics, and the real instructions are first exercised by the self-test on the board.

To repeat it, see [ml/tflm_compare](../ml/tflm_compare/README.md). One command builds TensorFlow Lite
Micro from its sources in both rounding modes, runs the three inputs and compares every layer of the two
C versions. The Python reference was compared once, through the files that
`python3 ml/make_person_model.py CLONE --dump FOLDER` writes.

## 5. Build for the target

The four folders in `projects/` were imported into e2 studio in headless mode on the PC where they were
written, and built from clean.

| Item | Value |
|---|---|
| IDE | e2 studio platform 26.4.2 |
| FSP | 6.5.0. Only this version was installed there, so the check ran on copies of the projects that e2 studio had retargeted from 6.3.0 to 6.5.0 |
| Compiler | Arm GNU Toolchain 13.2.Rel1, build arm-13.7, GCC 13.2.1. This is the version the projects ask for |
| Configuration | Debug, `-O2`, the warning options of a new RA project (`-Wall -Wextra -Wconversion -Wshadow` and more) |
| Steps | Import, FSP content generation, clean build of 51 to 53 source files per project including the FSP drivers, link, hex file |

| Project | Result | text | data | bss |
|---|---|---|---|---|
| `ra8d1_00_bringup` | 0 errors, 0 warnings | 58,084 | 18 | 3,871,338 |
| `ra8d1_01_vision_lab` | 0 errors, 0 warnings | 50,660 | 18 | 4,399,058 |
| `ra8d1_02_person_detect` | 0 errors, 0 warnings | 323,844 | 18 | 3,958,874 |
| `ra8d1_03_digit_touch` | 0 errors, 0 warnings | 72,580 | 18 | 3,544,018 |

Sizes are in bytes as `arm-none-eabi-size` prints them. `bss` is large because the frame buffers and
camera buffers in the SDRAM count as `bss`.

The last run of this build started from the unpacked archive `ek_ra8d1_e2studio_projects.zip`, so the
archive holds everything a build needs.

What this check shows. The sources, the FSP configuration, the linker script and the project settings
fit together, and every name the code uses from the generated FSP files exists. The generated pin table
(`ra_gen/pin_data.c`) of this build was read as well. All 39 SDRAM pins carry high drive strength and
the SDRAM clock carries high-speed high, which is the outcome of finding 1 in section 6.

### Against the driver sources of FSP 6.3.0

FSP 6.3.0 was not installed on that PC, so its generator did not run. Its sources are public, and a
second build used them.

| Item | Value |
|---|---|
| FSP sources | Tag `v6.3.0` of github.com/renesas/fsp. The 28 source files a project uses (BSP, board files, drivers) and all headers |
| Generated folders `ra_gen` and `ra_cfg` | Those of the 6.5.0 build above. One generated line was removed, the UART field `delay_cycles`, which 6.5.0 writes and the structure of 6.3.0 does not have |
| CMSIS core headers | Those of the 6.5.0 build |
| Compiler and options | The same as above, taken from the compile list e2 studio wrote |

| Project | Files compiled | Result | text | data | bss |
|---|---|---|---|---|---|
| `ra8d1_00_bringup` | 51 | 0 errors, 0 warnings | 57,896 | 20 | 3,871,316 |
| `ra8d1_01_vision_lab` | 51 | 0 errors, 0 warnings | 50,480 | 20 | 4,399,033 |
| `ra8d1_02_person_detect` | 53 | 0 errors, 0 warnings | 323,648 | 20 | 3,958,860 |
| `ra8d1_03_digit_touch` | 52 | 0 errors, 0 warnings | 72,400 | 20 | 3,544,004 |

What this adds. Every type, function and constant that the code takes from the FSP exists in 6.3.0, and
the drivers of 6.3.0 accept the generated settings. A script also compared `configuration.xml` with the
Renesas configurations for 6.3.0. All ten module instances and the BSP section use exactly the property
names found there.

### Inside an installed FSP 6.3.0

This was done later on a second PC, on 24 December 2026, on copies of the four project folders.

| Item | Value |
|---|---|
| IDE | e2 studio 2025-12 with FSP 6.3.0, headless mode |
| Compiler | GNU Arm 13.2.1.arm-13-7 |
| Steps | Import, FSP content generation, clean build, link, hex file |

| Project | Result | text | data | bss |
|---|---|---|---|---|
| `ra8d1_00_bringup` | 0 errors, 0 warnings | 57,900 | 18 | 3,871,330 |
| `ra8d1_01_vision_lab` | 0 errors, 0 warnings | 50,476 | 18 | 4,399,050 |
| `ra8d1_02_person_detect` | 0 errors, 0 warnings | 323,652 | 18 | 3,958,866 |
| `ra8d1_03_digit_touch` | 0 errors, 0 warnings | 72,396 | 18 | 3,544,010 |

These are the builds that ran on the board. The hex files have these SHA-256 values.

| Project | SHA-256 of the hex file |
|---|---|
| `ra8d1_00_bringup` | `17ae27af5770059fff1e9c8972c92258b998b198ee27a0b27db99165b864c075` |
| `ra8d1_01_vision_lab` | `6940ee3502f9d885b16001f8c399c42d468159a6baf2564eb250abe5662c5a29` |
| `ra8d1_02_person_detect` | `2d6206ad9338d8c78328fea76b3d343d812223aac0a216a2238411313c06da31` |
| `ra8d1_03_digit_touch` | `b001b36240267c340acac696090dcbebb84a722ab0ea090467899c04ac080099` |

A new build gives other values, because the programs contain their build date and time.

Three things were noticed.

1. That e2 studio installation had no compiler, and the first build stopped with
   `arm-none-eabi-gcc: not found`. Adding the `bin` folder of an installed GNU Arm 13.2 toolchain to
   `PATH` fixed it.
2. The headless run of e2 studio returned exit code 1 although every build finished with 0 errors and
   all files were written. The cause was not found.
3. The generator of FSP 6.3.0 removes `script/memory_regions.ld` from a project and writes the file into
   `Debug`. In a Git working copy this shows up as a deleted file. Do not commit that deletion.

## 6. Review against the Renesas sources

After the code was complete, the board layer (`common/board`), the start-up code and the FSP
configuration were read once more against Renesas' own projects for this board and against the FSP
driver sources. The reviewer had not written the code. The review was done by reading on a PC. Pin
settings and register tables were compared by script.

| Reference, all at tag `v6.3.0.example.1` or FSP 6.3.0 | Compared |
|---|---|
| `sdram/sdram_ek_ra8d1_ep` | SDRAM pins, BSP settings, place of the SDRAM start |
| `ceu/ceu_ek_ra8d1_ep` | Camera pins, capture module, sensor register tables, bus access, test pattern |
| `mipi_dsi/mipi_dsi_ek_ra8d1_ep` | Panel reset, set-up table, DSI commands, display timing, touch controller |
| `_quickstart/quickstart_ek_ra8d1_ep` | Clocks, the combined use of camera, display, touch and SDRAM, restart of the capture |
| `icu` and `sci_uart` examples | Buttons and console pins |
| FSP driver sources `r_ceu`, `r_glcdc`, `r_mipi_dsi`, `r_iic_master`, `r_sci_b_uart`, `r_gpt` and the BSP | What the drivers do with the settings, and in which states a call is allowed |

### Findings that were fixed

| # | Finding | Expected effect on the board | Fix |
|---|---|---|---|
| 1 | Six SDRAM pins had a weaker drive strength than in every Renesas project that starts the SDRAM through the BSP. The clock PA09, D7, D15 and DQM0 were at low, A8 and A9 at medium. The pin table came from the quickstart, which sets these pins in its own code | Unreliable SDRAM at 120 MHz, visible as noise on the screen or wrong camera data | `tools/gen_config.py` sets the values of the SDRAM example. A script finds 0 differences in all 39 SDRAM pins against three Renesas configurations |
| 2 | The camera driver discarded a frame whenever an error-like event of the capture unit had occurred during it. The Renesas projects use every frame and ignore these events, and with the supervision values the FSP sets, "HD missing" may occur on healthy frames | Possibly no camera picture at all | No event discards a frame. Events are counted in two groups and shown on the CAMERA page of the bring-up project |
| 3 | `board_delay_ms` could return up to one millisecond early | The 5 ms wait after Sleep Out in the panel set-up could be 4 ms | The function waits one tick more. The waits of the set-up table get 2 ms on top |
| 4 | A panel set-up command that was not confirmed stopped the application, although the display controller was running | Red LED with a display that may have worked | `lcd_init` succeeds when frames go out. `lcd_setup_result` reports the table separately |
| 5 | The DSI callback counted the interrupt "all actions finished" as a link error | More than a hundred "link errors" on the STATUS page of a healthy display | Only the failure bits of the status are counted |

Findings 1 and 2 could each have made the first session on the board fail in a way that looks like a
hardware fault. Neither can be seen by a compiler, a unit test or the simulator.

### Differences that were kept

| Difference from the references | Reason |
|---|---|
| Buttons trigger on the falling edge with the digital filter (ICU example: rising edge, no filter) | The switches pull the line low, so the falling edge is the press |
| The backlight starts off and is switched on after two black frames (display example: on from the start) | No flash of random memory content at power-up |
| The touch controller is read with a repeated start at 400 kHz (display example: stop and start at 100 kHz) | The quickstart reads it the same way on the same bus as the camera |
| The sensor starts with the live picture. The three test pattern registers are a table of their own | The camera example writes them only when its macro `OV3640_TEST_PATTERN` is 1 |
| The capture is restarted inside the frame end callback, with a recovery after one second without a frame | As in the quickstart. The recovery is an addition |
| Interrupt priorities differ in places (display 4, capture 5, I2C 8, buttons 10, console and DSI 12) | Chosen so that display and capture are served first. Every wait that depends on the tick runs outside interrupts |

### Found identical

LED and button pins, console pins, I2C pins and module, camera clock, capture pins and module properties,
clocks, display timing, DSI and PHY properties, the reset sequence of panel and touch controller, the
display start order, the panel set-up table (121 rows), the sensor register tables (92, 16 and 13
registers), the byte order of camera data, buffer alignment and the linker scripts.

Two slips in the references came to light on the way. The display example takes every delay of its
set-up table from the first row, so it waits 6 ms where the table says 120 ms and 5 ms. The camera
example tests the frame end event with `==`, which only works because no other event arrives together
with it.

### Not covered

- The drivers `r_icu` and `r_mipi_phy`, and the open and start paths of `r_mipi_dsi`, `r_glcdc` and
  `r_sci_b_uart`, were not read line by line. Their settings were compared with the references.
- `common/gfx`, `common/nn`, `common/util` and `common/vision` were read only for the camera byte order
  and for use of the C library. The PC tests of sections 1 to 4 cover them.
- A review by reading finds differences from code that works. It cannot show how the hardware reacts.
  Whether the capture unit reports sync events on healthy frames, how much margin the SDRAM signals
  have and how the touch axes are oriented are questions for the board.

## 7. What the board session settled

These points could only be settled with the hardware.

| # | Question | How the projects answer it | Result |
|---|---|---|---|
| 1 | Does the console print on the J-Link virtual COM port? | Banner after reset | Yes |
| 2 | Is the SDRAM set up correctly? | `[PASS] SDRAM`, then the MEMORY page | Yes, 0 wrong words in 32 MB |
| 3 | Does the panel accept the set-up commands and show a stable picture? | STATUS page visible, LCD page patterns | Yes |
| 4 | Are colour order and geometry right? | LCD page, colour bars and frame | Pages work, no detailed check recorded |
| 5 | Is the frame swap free of tearing? | Any page while a finger moves on the TOUCH page | No tearing was reported, not examined separately |
| 6 | Do the touch axes match the screen? | TOUCH page. Three macros in `touch.c` correct a mirrored or swapped axis | Yes, drawn digits are recognised |
| 7 | Does the sensor answer and deliver frames? | `[PASS] Camera`, CAMERA page | Yes |
| 8 | Are byte order and colour conversion right? | CAMERA page, TEST PATTERN | Yes, the test pattern passes with a largest colour difference of 3 (limit 8) |
| 9 | Is the cache handling right? | CAMERA page, DATA CACHE off and on must show the same picture | The test pattern passes with the cache off. A direct comparison was not recorded |
| 10 | Do the Helium kernels give the reference results on the real chip? | Self-test lines of the other three projects | Yes, exact in all three |
| 11 | How fast is everything? | BENCHMARK in the vision lab, timing lines in the two network projects | Measured, see [08_board_results.md](08_board_results.md) |

[05_troubleshooting.md](05_troubleshooting.md) has a section for each of the first nine points.

## 8. Statements in the documents and where they come from

| Kind of statement | Source |
|---|---|
| Pin names, switch settings, connector names | Renesas example projects for the EK-RA8D1, tag `v6.3.0.example.1`, and their readme files |
| Clock tree, display timing, interrupt priorities | `configuration.xml` of the projects |
| Memory addresses and sizes | Linker map files of the build in section 5 |
| Counts of checks, accuracy figures, network outputs | Output of the commands in sections 1 to 4 |
| Times and speeds on screenshots | Placeholders of the simulator |
| Times and speeds in the text and tables | Measured on the board, see [08_board_results.md](08_board_results.md) |
