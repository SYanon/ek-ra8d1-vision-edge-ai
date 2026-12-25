# The PC simulator and the unit tests

This part is optional. Nothing in `host/` is needed to build or run the firmware. It exists so that the
logic, the arithmetic and the screens can be tested without a board, and it is where the pictures in the
READMEs come from.

## What it is

Applications use the board only through the headers in `common/board/`. The file `host/sim/sim.c`
implements those headers for a PC.

| Board function | In the simulator |
|---|---|
| Display | A 480 x 854 frame buffer in memory that can be saved as a picture |
| Touch | A finger position set by the test script |
| Buttons, console keys | Events injected by the test script |
| Console output | Collected in a text buffer that the test can search |
| Camera | Synthetic 640 x 480 YCbCr frames. A moving disc on a patterned background, a flat gray frame, or a gray picture supplied by the test |
| Time | A simulated clock. It advances by one display period per presented frame and by a small fixed step per clock read |
| SDRAM test area | 1 MB of ordinary memory |
| LEDs | A state the test can read |

The application sources in `apps/` and the modules in `common/` (apart from `common/board/*.c`) are
compiled unchanged. The Helium kernels are compiled too. `common/util/mve_emu.h` supplies C models of the
intrinsics when `HOST_MVE_EMULATION` is defined.

## Running it

Needed are a C compiler with sanitizer support (clang or gcc), `make` and Python 3. On Windows the
simplest route is WSL with Ubuntu, where `sudo apt install build-essential python3` provides everything.
Linux and macOS work as they are.

```bash
cd host
```

```bash
make test
```

```bash
make shots
```

`make test` builds and runs the unit tests. The output ends with `ALL HOST TESTS PASSED`.

| Test | Checks | Subject |
|---|---|---|
| `test_fmt` | 50 | The small printf formatter against the `snprintf` of the C library, plus truncation and malformed format strings |
| `test_vision` | 545 | Colour conversion, scaling, histogram functions, and every kernel as scalar and as Helium model on 50 rounds of random data with random lengths |
| `test_nn` | 4856 | Rounding with known answers, 1200 random layers scalar against Helium model with a guard byte behind the output, pooling, the person model with its stored vectors |

`make shots` runs every application under its scripted scenario and converts the saved screens to PNG
files in `host/out/shots`. The output ends with `ALL SCENARIOS PASSED`.

| Scenario | Checks | What it plays |
|---|---|---|
| `bringup` | 16 | All five pages, the memory test, the camera test pattern, a missing camera |
| `vision_lab` | 9 | Every mode, Helium on and off, the benchmark, a missing camera |
| `person_detect` | 17 | Both stored pictures shown to the simulated camera with both kinds of kernels, source switching, a missing camera |
| `digit_touch` | 12 | Ten digits drawn as line figures with a simulated finger, the ten stored MNIST digits |

To see what an application prints on its serial console, run a scenario by hand with `SIM_CONSOLE` set.

```bash
SIM_CONSOLE=1 out/app_bringup out/shots
```

All programs are built with the address sanitizer and the undefined behaviour sanitizer. A stray pointer
or an overflowing shift stops the run with a report.

## Limits

The simulator cannot say anything about the following, and no document in this repository claims
otherwise.

1. Speed. Every duration on a simulator screenshot is a placeholder produced by the simulated clock.
2. Real Helium instructions. The PC runs C models of them.
3. The drivers in `common/board/*.c`, the FSP configuration, the panel set-up table and the sensor
   register tables. None of that code runs on the PC.
4. Caches, interrupts and their timing.

## Writing a scenario

A scenario is a small C file in `host/scenarios/` with the name of the application folder. The helpers
are in `host/sim/scenario.h`.

```c
#include "scenario.h"

int main (int argc, char ** argv)
{
    scenario_begin("scenario my_app", argc, argv);   /* resets the simulator, calls app_init() */

    frames(5);                                       /* five passes of app_step()              */
    tap(120, 430);                                   /* finger down and up at a position       */
    EXPECT_CONSOLE("Mode EDGES");                    /* the application printed this           */
    EXPECT(sim_led_state(1));                        /* green LED is on                        */
    shot("my_app_edges");                            /* saves the screen                       */

    return scenario_end();
}
```

The Makefile picks up every file in `host/scenarios/` by itself and links it with the application of the
same name.

## Regenerating the README pictures

```bash
python3 ../tools/contact_sheet.py ../apps/bringup/images/screens_1.png out/shots/bringup_1_status.ppm out/shots/bringup_2_lcd_bars.ppm out/shots/bringup_5_touch.ppm
```

The same command with other file names produces the other pictures.
