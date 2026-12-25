# ra8d1_00_bringup

Board bring-up and diagnostics for the Renesas EK-RA8D1 with its LCD and camera boards.

This is the first program to run on a kit. It checks every part the other three projects depend on and
shows the result on the LCD and on the serial console. When something does not work in another project,
come back here first.

![Status, LCD and touch pages](images/screens_1.png)

![Memory, camera and camera test pattern pages](images/screens_2.png)

The pictures are renders from the PC simulator of this repository, not photos of the board. The camera
picture is synthetic and every speed and time on them is a placeholder. The program itself has run on a
real board, and all start-up checks passed. The measured values are in the tables below and in
`docs/08_board_results.md` ([link](../../docs/08_board_results.md)).

![Camera test pattern on the board](../../docs/photos/bringup.jpg)

This is a photo of the CAMERA page on the board. It shows while this file sits inside the repository tree.

## What it checks

| Page | Content |
|---|---|
| STATUS | Start-up checks of CPU clock, SDRAM, display, touch controller and camera sensor, a scan of the I2C bus, and live counters for buttons, touch, screen updates and vertical sync interrupts |
| LCD | Seven patterns. Labelled colour bars, a geometry pattern with a one pixel frame at the outermost pixels, then solid red, green, blue, white and black for a pixel check. Tap for the next one |
| TOUCH | Up to five fingers with coordinates and a trail, plus what the controller reports about itself |
| MEMORY | Test of the upper 32 MB of the SDRAM. Address lines first, then two complementary patterns, then write and read speed with the data cache on and off |
| CAMERA | Live picture, counters of frames, capture errors, capture restarts and sync events of the capture unit, and the sensor's built-in colour bars compared with the colours they should have |

## Program flow

```mermaid
flowchart TD
    A["Reset<br/>clocks, pins, SDRAM"] --> B["board_init<br/>time base, console, buttons"]
    B --> C["run_checks"]
    C --> C1["CPU clock 480 MHz"] --> C2["SDRAM, both halves"] --> C3["Display start"]
    C3 --> C4["Touch GT911"] --> C5["Camera OV3640"] --> C6["I2C bus scan"]
    C6 --> D{"Any check failed?"}
    D -- "no" --> G["Green LED on"]
    D -- "yes" --> F["Red LED on"]
    G --> L["app_step, once per screen"]
    F --> L
    L --> K["Read touch, console keys, S1 and S2"]
    K --> M["Blink blue LED<br/>run a slice of the memory test"]
    M --> P["Draw the page<br/>STATUS, LCD, TOUCH, MEMORY or CAMERA"]
    P --> S["lcd_present<br/>swap at vertical blanking"]
    S --> L
```

A failed check does not stop the program. The rest keeps working.

## Hardware under test

```mermaid
flowchart LR
    subgraph EXT["Expansion boards"]
        LCD["MIPI LCD<br/>ILI9806E, J58"]
        TP["Touch GT911<br/>0x14 or 0x5D"]
        CAM["Camera OV3640<br/>0x3C, J59"]
    end
    subgraph BRD["EK-RA8D1"]
        MCU["RA8D1<br/>Cortex-M85"]
        RAM["SDRAM 64 MB"]
        IO["S1, S2, three LEDs"]
        JL["On-board J-Link"]
    end
    MCU -- "MIPI DSI" --> LCD
    MCU -- "IIC1" --- TP
    MCU -- "IIC1" --- CAM
    CAM -- "8 bit parallel, CEU" --> MCU
    MCU -- "external bus" --- RAM
    MCU --- IO
    MCU -- "SCI9" --- JL
    JL -- "USB DEBUG1" --- PC["PC"]
```

## What you need

1. EK-RA8D1 with the MIPI LCD board on J58 and the camera board on J59.
2. SW1 set as below. All other positions OFF.

   | SW1-3 CAMERA | SW1-7 SDRAM |
   |---|---|
   | ON | ON |

3. A micro USB cable on the debug USB port.

The details are in `docs/01_hardware_setup.md` of the repository
([link](../../docs/01_hardware_setup.md), valid while this file sits inside the repository tree).

The program also runs with the LCD or the camera board missing, and the rest keeps working. The display
check cannot detect a missing LCD board and still reports PASS. The section on the console output below
explains why.

## Build and run

The full walk-through is `docs/02_build_and_debug_windows.md`
([link](../../docs/02_build_and_debug_windows.md)). The short form for e2 studio 2025-12 with FSP 6.3.0
is this.

1. **File > Import... > General > Existing Projects into Workspace**, select this folder or the zip file.
2. Open `configuration.xml` and press **Generate Project Content**.
3. Build with the hammer button. The result is `Debug/ra8d1_00_bringup.elf`.
4. Open a serial terminal on the port named "JLink CDC UART Port" with 115200 baud, 8 data bits, no
   parity, 1 stop bit.
5. **Run > Debug Configurations...**, select `ra8d1_00_bringup Debug_Flat`, press **Debug**.
6. Press **Resume** twice. The first stop is the reset handler, the second is `main`.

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
    GCC --> ELF["Debug/ra8d1_00_bringup.elf and .hex"]
    ELF --> JL["J-Link on DEBUG1"]
    JL --> MCU["RA8D1 code flash<br/>0x02000000"]
    MCU --> COM["JLink CDC UART Port<br/>115200 8N1"]
```

**In the IDE.** Build with the hammer button. Start **Run > Debug Configurations >
ra8d1_00_bringup Debug_Flat** and press **Resume** (F8) twice.

**On the command line.** Build without opening the IDE window, from the folder that contains the project.

```bat
e2studioc.exe -nosplash -application org.eclipse.cdt.managedbuilder.core.headlessbuild ^
  -data C:\ws\ra8d1 -import "%CD%\ra8d1_00_bringup" -cleanBuild ra8d1_00_bringup/Debug
```

Then put these lines into a file `flash.jlink` and run
`JLink.exe -device R7FA8D1BH -if SWD -speed 4000 -CommandFile flash.jlink`.

```
connect
r
loadfile ra8d1_00_bringup\Debug\ra8d1_00_bringup.hex
r
g
exit
```

**In the serial monitor.** Send plain text, one lowercase character at a time. Hex and binary are not
needed, and any line ending works. Send `r` first. It prints the start-up report again.

The full guide with the VS Code steps is `docs/02_build_and_debug_windows.md`
([link](../../docs/02_build_and_debug_windows.md)).

## Controls

| Input | Action |
|---|---|
| Tabs at the bottom of the screen | Select a page |
| Button S2 | Next page. This works without the touch panel |
| Button S1 | Toggles the red LED and counts on the STATUS page. A simple check of the button interrupt |
| Console keys `1` to `5` | Select a page |
| Console key `r` | Print the start-up report again |
| Console key `m` | Start the memory test |
| Console key `t` | Sensor test pattern on or off |

| LED | Meaning |
|---|---|
| Green | All start-up checks passed |
| Red, steady | At least one start-up check failed (S1 toggles this LED too) |
| Blue, blinking once per second | The main loop runs |
| Red, fast blinking | A driver could not start, see the `FATAL` line on the console |
| Red, slow blinking | Hard fault, see the report on the console |

## What the console should show

The report lines and the memory test below match what the board printed. The build date will differ. The
speeds are from one run on the test board, taken before the LCD and camera boards were connected. The
`Page` lines and the camera test pattern line are from the PC simulator.

```
==== EK-RA8D1 bring-up and diagnostics ====
[INFO] Console    SCI9 on the J-Link USB port, 115200 8N1
[INFO] Firmware   FSP 6.3.0, built Dec 24 2026
[PASS] CPU clock  480 MHz, data cache on
[PASS] SDRAM      64 MB at 0x68000000, both halves answer
[PASS] Display    480 x 854 MIPI DSI, 0 link errors
[PASS] Touch      GT911 fw 0x1060 at 0x14, 480 x 854
[PASS] Camera     OV3640 id 0x364C, 0 register mismatches
[INFO] I2C bus    2 device(s): 0x14 0x3C
Result: ALL CHECKS PASSED. Green LED = all passed, red LED = something failed.
Keys: 1 status, 2 lcd, 3 touch, 4 memory, 5 camera, r report, m memory test, t test pattern
Page MEMORY
Memory test on 32 MB at 0x6A000000
  address lines: PASS (mask 0x00000000)
  pattern A: PASS, 0 wrong words
  pattern B: PASS, 0 wrong words
  cache on:  write 107.4 MB/s, read 93.9 MB/s
  cache off: write 106.8 MB/s, read 24.2 MB/s
Page CAMERA
Camera test pattern on: ok
```

The touch controller answers on 0x14 or on 0x5D, depending on the level of its interrupt pin during
reset. Both are accepted. The firmware number of the touch controller and the count of register
mismatches can differ on another kit.

The `Display` line reports PASS even without an LCD board, because the panel cannot be detected over the
MIPI link. Always confirm the picture by eye.

## First session checklist

Work from top to bottom. Each line depends on the ones above it. `docs/05_troubleshooting.md` has a
section for every line.

| # | Check | Expected | Result |
|---|---|---|---|
| 1 | Banner on the serial console | Text as above | Pass |
| 2 | `[PASS] SDRAM` | Both halves answer | Pass |
| 3 | LCD shows the STATUS page | Sharp text, no flicker | Works |
| 4 | LCD page, colour bars | Bar colours match their labels | Page works, details not recorded |
| 5 | LCD page, geometry | White frame visible on all four edges | Page works, details not recorded |
| 6 | TOUCH page | Trail follows the finger, corners match | Works, corners not recorded |
| 7 | MEMORY page | MEMORY OK | Pass, 0 wrong words |
| 8 | CAMERA page | Live picture, upright, natural colours | Works |
| 9 | CAMERA page, TEST PATTERN | Eight bars, all within tolerance | Pass, largest difference 3 |
| 10 | CAMERA page, DATA CACHE off and on | Picture stays correct, only slower | Test pattern passes with the cache off, 3.9 frames per second |

Numbers worth writing down for the other projects. The SDRAM speeds were measured without the LCD and
camera boards.

| Measurement | Where | Value |
|---|---|---|
| SDRAM write and read speed, cache on | MEMORY page | 107.4 and 93.9 MB/s |
| SDRAM write and read speed, cache off | MEMORY page | 106.8 and 24.2 MB/s |
| Camera frames per second | CAMERA page, line "Frames from the sensor" | About 7.5, measured in the person detector |
| YCbCr to RGB565 conversion with 4:3 downscale | CAMERA page | Not recorded |
| Capture errors and restarts after ten minutes | CAMERA page, line "Capture errors / restarts" | Not recorded |
| Sync events after ten minutes and their kinds | CAMERA page, line "Sync events of the capture unit" | Not recorded |
| DSI link errors | STATUS page | 0 |

## How it works

`src/hal_entry.c` calls `board_init`, then `app_init` once and `app_step` forever. The application is
the single file `src/app/app.c`. One call of `app_step` draws one complete screen.

| Topic | Where to read |
|---|---|
| Start-up checks | `run_checks` in `src/app/app.c`. Each check adds one line with `item_add` |
| SDRAM size check | `board_sdram_halves_distinct` in `src/board/board.c`. It writes different values to the same offset in both halves. A 32 MB memory would mirror them |
| Memory test in slices | `mem_step`. The test does 2 MB per screen update, so the display stays alive |
| Address line test | `memtest_address_write` and `memtest_address_check` in `src/util/memtest.c` |
| Touch trail | `page_touch`. The points are kept in a ring and redrawn every frame |
| Test pattern comparison | `page_camera`. The average colour of each bar is compared with the expected colour |
| Panel set-up and frame swap | `src/board/lcd.c` |
| Sensor set-up and capture | `src/board/camera.c` |

## What I learnt here

1. A bring-up program pays for itself the first time something fails in a larger application. Every
   later problem starts with "does bring-up still pass?".
2. A memory test has to test the addressing before the data. A pattern test alone can pass on a memory
   whose upper address line is stuck.
3. A sensor test pattern checks the whole path from the sensor pins to the pixel format in one step, with
   known colours.
4. Switching the data cache off at run time is a cheap way to tell cache handling mistakes from all other
   causes.
5. Long work has to be cut into slices in a design that redraws the screen in the main loop.

The complete list with explanations is `docs/04_lessons_learnt.md`.

## Ideas for extensions

1. Add a page for the user's own expansion hardware on the Pmod or Arduino headers.
2. Log the start-up report to a file on a USB stick.
3. Measure the real refresh rate from the vertical sync interrupt count and show it.
