# ra8d1_01_vision_lab

Live image processing on the Renesas EK-RA8D1, with every kernel written twice. One version is plain C,
the other uses Arm Helium (MVE) intrinsics by hand. A button switches between them while the picture
runs, and the screen shows what each stage costs in microseconds.

![Colour, edges and outline modes](images/screens_1.png)

![Threshold, motion and heat modes](images/screens_2.png)

The pictures are renders from the PC simulator of this repository, not photos of the board. The camera
scene is synthetic and every time and frame rate on them is a placeholder. The program has run on a real
board, and its benchmark is in the table below and in `docs/08_board_results.md`
([link](../../docs/08_board_results.md)).

## What it does

The OV3640 camera delivers 640 x 480 pixels in YCbCr 4:2:2. Each frame is reduced to 480 x 360, processed
in one of eight modes and shown on the 480 x 854 MIPI display.

| Mode | Processing | Kernel that is timed |
|---|---|---|
| COLOR | Colour conversion to RGB565 | none |
| GRAY | Brightness only | none |
| EDGES | Gradient magnitude | Sobel 3 x 3 |
| OUTLINE | Strong edges painted green over the colour picture | Sobel 3 x 3 |
| THRESH | Black and white at a level chosen by Otsu's method | threshold |
| MOTION | Difference to the previous frame, share of changed pixels | absolute difference, count |
| EQUAL | Histogram equalisation | table lookup (scalar only) |
| HEAT | Brightness in false colours | none |

Under the picture are a brightness histogram of the current frame, the camera frame rate, and the time of
three stages. "Convert" is the reduction from the camera format, "Statistics" is the histogram and the
mean, "Kernel" is the kernel of the mode.

## Program flow

```mermaid
flowchart TD
    A["Start<br/>display, touch, camera"] --> T{"Helium and scalar kernels<br/>give identical results?"}
    T -- "yes" --> H["Use Helium, green LED on"]
    T -- "no" --> S["Stay with scalar"]
    H --> L["app_step"]
    S --> L
    L --> K["Read touch, keys, S1 and S2"]
    K --> N{"New camera frame<br/>and not frozen?"}
    N -- "yes" --> P["process_frame"]
    N -- "no" --> D["Draw picture, histogram,<br/>times and buttons"]
    P --> D
    D --> B["lcd_present"]
    B --> L
    K -. "key b or BENCHMARK" .-> Q["run_benchmark<br/>all kernels, both versions"]
```

The benchmark runs between drawing the buttons and drawing the measurements of the same screen.

## One frame through the kernels

```mermaid
flowchart LR
    CAM["OV3640<br/>640 x 480 YCbCr"] --> BUF["CEU<br/>3 buffers in SDRAM"]
    BUF --> CONV["Convert<br/>gray 480 x 360"]
    CONV --> STAT["Statistics<br/>histogram, mean"]
    STAT --> M{"Mode"}
    M -- "EDGES, OUTLINE" --> SOB["Sobel 3 x 3"]
    M -- "THRESH" --> THR["Otsu level, threshold"]
    M -- "MOTION" --> DIF["absdiff, count"]
    M -- "EQUAL" --> EQ["lookup table"]
    M -- "COLOR, GRAY, HEAT" --> PAL["palette or colour"]
    SOB --> LCD["Screen"]
    THR --> LCD
    DIF --> LCD
    EQ --> LCD
    PAL --> LCD
```

COLOR and OUTLINE also convert the frame to RGB565 in the first stage.

## What you need

1. EK-RA8D1 with the MIPI LCD board on J58 and the camera board on J59.
2. SW1-3 (CAMERA) ON and SW1-7 (SDRAM) ON, all other positions OFF.
3. A micro USB cable on the debug USB port.
4. A kit that passes `ra8d1_00_bringup`. Run that project first.

## Build and run

The steps are the same as for the bring-up project and are described in
`docs/02_build_and_debug_windows.md` ([link](../../docs/02_build_and_debug_windows.md)). Import the
project, press **Generate Project Content** in `configuration.xml`, build, start the debug configuration
`ra8d1_01_vision_lab Debug_Flat` and press **Resume** twice.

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
    GCC --> ELF["Debug/ra8d1_01_vision_lab.elf and .hex"]
    ELF --> JL["J-Link on DEBUG1"]
    JL --> MCU["RA8D1 code flash<br/>0x02000000"]
    MCU --> COM["JLink CDC UART Port<br/>115200 8N1"]
```

**In the IDE.** Build with the hammer button. Start **Run > Debug Configurations >
ra8d1_01_vision_lab Debug_Flat** and press **Resume** (F8) twice.

**On the command line.** Build without opening the IDE window, from the folder that contains the project.

```bat
e2studioc.exe -nosplash -application org.eclipse.cdt.managedbuilder.core.headlessbuild ^
  -data C:\ws\ra8d1 -import "%CD%\ra8d1_01_vision_lab" -cleanBuild ra8d1_01_vision_lab/Debug
```

Then put these lines into a file `flash.jlink` and run
`JLink.exe -device R7FA8D1BH -if SWD -speed 4000 -CommandFile flash.jlink`.

```
connect
r
loadfile ra8d1_01_vision_lab\Debug\ra8d1_01_vision_lab.hex
r
g
exit
```

**In the serial monitor.** Send plain text, one lowercase character at a time. Hex and binary are not
needed, and any line ending works. Send `b` to run the benchmark. The table is printed on the console and shown on the screen.

The full guide with the VS Code steps is `docs/02_build_and_debug_windows.md`
([link](../../docs/02_build_and_debug_windows.md)).

## Controls

| Input | Action |
|---|---|
| Two rows of mode buttons | Select the mode |
| HELIUM or button S1 or key `h` | Switch between the Helium and the scalar kernels |
| Button S2 or key `m` | Next mode |
| MIRROR | Flip the picture left to right |
| FREEZE or key `f` | Hold the current frame |
| BENCHMARK or key `b` | Time all kernels in both versions. The table appears at the bottom and on the console |

| LED | Meaning |
|---|---|
| Green | The Helium kernels are in use |
| Red | MOTION mode only. More than 1.5 % of the pixels changed |

## What the console should show

Start-up text as on the board, with the times left out here. They are in the next section. The build date
will differ.

```
==== EK-RA8D1 vision lab ====
FSP 6.3.0, CPU 480 MHz, built Dec 23 2026 02:49:24
Helium self-test: PASS, vector kernels enabled
Keys: m next mode, h Helium on/off, b benchmark, f freeze
Mode GRAY
Kernels: scalar
Kernels: Helium

Kernel benchmark (Helium build)
          image in SDRAM, us    64x48 in cache, ns
kernel    scalar helium  gain   scalar helium  gain
absdiff      ...    ...   ...x     ...    ...   ...x
threshold    ...    ...   ...x     ...    ...   ...x
sum          ...    ...   ...x     ...    ...   ...x
count        ...    ...   ...x     ...    ...   ...x
sobel 3x3    ...    ...   ...x     ...    ...   ...x
```

## The experiment

The benchmark answers two questions.

1. How much faster is hand written Helium code than what the compiler produces from plain C?
2. How much of that survives when the data does not fit into the cache?

Each kernel runs on two inputs. The first is the camera image of 172,800 pixels in the SDRAM, timed in
microseconds. The second is a 64 x 48 block in the internal RAM. It has 3 KB per image, so two inputs and
the output together stay inside the data cache. One pass over it takes only a few microseconds, so it
runs 100 times in a row and the result is given in nanoseconds per pass. Each measurement is repeated six
times and the fastest run counts, because it is the one least disturbed by interrupts.

Measured on the board. The values are medians of three runs, and the gain is computed from them.

| Kernel | Camera image, scalar (us) | Camera image, Helium (us) | Gain | Small block, scalar (ns) | Small block, Helium (ns) | Gain |
|---|---|---|---|---|---|---|
| absdiff | 8510 | 8114 | 1.05 | 44,880 | 4900 | **9.16** |
| threshold | 7115 | 6098 | 1.17 | 38,490 | 5680 | **6.78** |
| sum | 1592 | 1815 | 0.88 | 12,880 | 2870 | **4.49** |
| count | 1586 | 1651 | 0.96 | 19,280 | 11,680 | **1.65** |
| sobel 3x3 | 8239 | 8491 | 0.97 | 109,810 | 49,610 | **2.21** |

My expectation before the first run on the board. The gain on the small
block should be large for the simple kernels, since they do very little per pixel and Helium handles 16
pixels per instruction. On the camera image the same kernels should gain much less, because the time is
then set by how fast the SDRAM delivers data. Sobel does more arithmetic per pixel and should keep more of
its gain on the large image.

The result. The first two expectations hold. The one about Sobel was wrong. Its gain disappears on the
camera image like that of the others. The likely reason is that the SDRAM sets the time there. Scaled up
from the cached block, the Helium version would need about 2.8 ms, and it took 8.5 ms.

Two details make the comparison fair.

1. The scalar versions carry the attribute `optimize("no-tree-vectorize")`. Without it GCC vectorises
   some of the simple loops by itself at `-O2` and the "scalar" column would be Helium code too.
2. The Helium versions are enabled only after `vis_selftest()` has shown on this chip that both versions
   of every kernel give identical results. The result is on the screen and on the console.

## A Helium kernel in full

The absolute difference of two images, from `src/vision/filters.c`.

```c
void vis_absdiff_helium (const uint8_t * a, const uint8_t * b, uint8_t * dst, uint32_t n)
{
    while (n > 0U)
    {
        mve_pred16_t active = vctp8q(n);
        uint8x16_t   va     = vld1q_z_u8(a, active);
        uint8x16_t   vb     = vld1q_z_u8(b, active);

        vst1q_p_u8(dst, vabdq_x_u8(va, vb, active), active);

        a   += 16;
        b   += 16;
        dst += 16;
        n    = (n > 16U) ? (n - 16U) : 0U;
    }
}
```

`vctp8q(n)` builds a mask that is true for the first `n` of the 16 byte lanes. Loads, the operation and
the store all take that mask. The last pass of the loop therefore handles the remaining 1 to 15 pixels
without reading or writing beyond the buffers, and no separate clean-up loop is needed.

## How it works

| Topic | Where to read |
|---|---|
| One frame from camera to result | `process_frame` in `src/app/app.c` |
| Reduction 640 x 480 to 480 x 360 and colour conversion | `src/vision/convert.c` |
| Kernels, scalar and Helium, and the self-test | `src/vision/filters.c` |
| Benchmark | `run_benchmark` in `src/app/app.c` |
| Camera driver with three frame buffers | `src/board/camera.c` |
| Frame swap at vertical blanking | `lcd_present` in `src/board/lcd.c` |

The working images are in the SDRAM (`BOARD_SDRAM_NOINIT`). The camera writes into one of three buffers
while the application reads another one. `camera_acquire` invalidates the data cache for the frame it
hands out, since the capture unit writes to memory behind the back of the cache.

## What I learnt here

1. Tail predication removes the clean-up loop and with it a classic source of off-by-one mistakes.
2. The lane width has to follow the intermediate result. A Sobel gradient of 8 bit pixels needs 16 bit
   lanes, so one instruction handles 8 pixels and not 16.
3. A scalar baseline has to be protected from the auto-vectoriser, or the comparison measures nothing.
4. Vector code needs a bit exact scalar twin and a self-test on the target. The same sources run in the
   PC tests through C models of the intrinsics, which finds logic errors early.
5. On a large image in external memory the memory sets the pace. Measuring both cases shows which one
   an optimisation is aimed at.

The complete list with explanations is `docs/04_lessons_learnt.md`.

## Ideas for extensions

1. A Helium version of the colour conversion, which is the most expensive stage outside the kernels.
2. A 3 x 3 box or Gaussian blur before the Sobel filter.
3. Motion detection in a grid of cells with the result as an overlay.
4. A second benchmark column with the data cache switched off.
5. Processing in strips that are copied to internal RAM first, to bring the Helium gain to large images.
