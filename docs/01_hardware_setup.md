# Hardware setup

Everything needed is in the EK-RA8D1 box. Nothing has to be soldered or wired by hand.

## Parts

| Part | Notes |
|---|---|
| EK-RA8D1 main board | R7FA8D1BHECBD, Arm Cortex-M85 at 480 MHz, 64 MB SDRAM, J-Link on-board debugger |
| MIPI graphics expansion board | 4.5 inch LCD, 480 x 854 pixels, ILI9806E display controller, GT911 capacitive touch controller |
| Camera expansion board | OV3640 image sensor with an 8 bit parallel video port |
| Micro USB cable | Goes to the debug port. It powers the board, carries the debugger and carries the serial console |
| Windows PC | With e2 studio and a terminal program, see [02_build_and_debug_windows.md](02_build_and_debug_windows.md) |

## Connections

1. Unplug USB before plugging or removing an expansion board.
2. Plug the MIPI graphics expansion board into connector **J58** of the main board.
3. Plug the camera expansion board into connector **J59**.
4. Connect the micro USB cable to the debug port of the main board (marked DEBUG1) and to the PC.

Leave all jumpers in their factory positions. They select the on-board J-Link debugger, which is what the
debug configurations of the projects expect. The factory positions are listed in the EK-RA8D1 Quick Start
Guide from Renesas.

## Configuration switch SW1

The camera and the SDRAM share MCU pins with other board functions. The eight way DIP switch SW1 decides
which function gets the pins. Set it like this before power-up.

| Switch | Function | Position |
|---|---|---|
| SW1-1 | PMOD1 | OFF |
| SW1-2 | TRACE | OFF |
| SW1-3 | CAMERA | **ON** |
| SW1-4 | ETHA | OFF |
| SW1-5 | ETHB | OFF |
| SW1-6 | GLCD | OFF |
| SW1-7 | SDRAM | **ON** |
| SW1-8 | I3C | OFF |

This is the setting Renesas gives for its own camera example on this kit. SW1-6 (GLCD) stays OFF because
it belongs to the parallel RGB display connector. The MIPI display on J58 needs no switch.

With SW1-7 OFF nothing works, because the frame buffers of the display live in the SDRAM. With SW1-3 OFF
the display and touch still work, and the camera either does not answer or delivers no frames.

The switch block sits below the RENESAS RA logo, left of the Ethernet socket. Use the numbers and the ON
mark on the switch itself.

The board test was done with exactly this setting. The camera was connected to J59 with loose wires of
about 15 cm there and worked. Plugging the camera board in directly is the better choice, because long
wires on a parallel video bus can cause picture errors.

## What the firmware uses on the board

| Function | MCU resource | Remarks |
|---|---|---|
| Display data | MIPI DSI, 2 data lanes, driven by the GLCDC | 480 x 854, RGB565 frame buffer in SDRAM |
| Display and touch reset | P10_01 | One line resets both chips |
| Display backlight | P4_04 | Switched on after the first frames are black |
| Touch controller | IIC1 (SDA P5_11, SCL P5_12), interrupt line P5_10 | GT911 at address 0x14 or 0x5D. The firmware polls it |
| Camera control | IIC1, same bus as the touch controller | OV3640 at address 0x3C |
| Camera clock | GPT3 output on P4_03 | 24 MHz |
| Camera data | CEU, 8 data lines plus pixel clock, HSYNC and VSYNC | 640 x 480, YCbCr 4:2:2 |
| Camera power down | P7_04 | Low means the sensor is powered |
| Serial console | SCI9 through the J-Link debugger | Shows up on the PC as a COM port, 115200 baud, 8 data bits, no parity, 1 stop bit |
| User button S1 | P0_09, IRQ13 | Low when pressed |
| User button S2 | P0_08, IRQ12 | Low when pressed |
| LED1 blue | P6_00 | |
| LED2 green | P4_14 | |
| LED3 red | P1_07 | |
| SDRAM | External bus, chip select area at 0x68000000 | 64 MB |

## What each project needs

| Project | Display | Touch | Camera |
|---|---|---|---|
| ra8d1_00_bringup | Wanted. Without it the report still appears on the serial console | Optional, button S2 changes pages | Optional, reported as failed if missing |
| ra8d1_01_vision_lab | Needed | Optional, buttons and console keys do the same | Needed for a live picture |
| ra8d1_02_person_detect | Needed | Optional | Optional. Without it the stored test pictures are classified |
| ra8d1_03_digit_touch | Needed | Needed for drawing. Button S2 shows stored digits without it | Not used |

## LED signals common to all projects

| Signal | Meaning |
|---|---|
| Red LED blinks fast, about five times a second | A driver failed during start-up and the program stopped. The serial console shows a line that starts with `FATAL` |
| Red LED blinks slowly, once a second | The CPU took a hard fault. The serial console shows the fault registers and the program counter |
| No LED at all, dark screen | The program is not running. Check the debugger connection and that the program was resumed after download |

Each project README lists what the LEDs mean while that project runs normally.

## First power-up

Start with `ra8d1_00_bringup`. It checks every part in the table above, one after another, and says which
one is at fault. Run the other projects once it reports that all checks passed.
