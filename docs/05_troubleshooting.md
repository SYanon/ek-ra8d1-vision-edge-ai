# Troubleshooting on the board

All four projects have run on one EK-RA8D1 (see [08_board_results.md](08_board_results.md)). The cases
below were written before that from the code and the Renesas sources, and most of them did not occur.
Every case names the place in the code to look at.

One case did occur. The display check says PASS with no LCD board connected, because the panel cannot be
detected over the MIPI link. A dark screen with a passed display check means that the LCD board and its
seat on J58 should be looked at first.

Work in this order. It follows the dependencies between the parts.

1. Serial console
2. Display
3. Touch
4. SDRAM test
5. Camera
6. Applications

`ra8d1_00_bringup` reports on all of them, so always start there.

## Reading the signals

| Signal | Meaning | Next step |
|---|---|---|
| Red LED blinks fast | `board_fatal` was called. A driver refused to start | Read the `FATAL` line on the console. It names the part and the FSP error code |
| Red LED blinks slowly | Hard fault | Read the fault report on the console, see "Hard fault" below |
| Blue LED blinks (bring-up project) | The main loop runs | If the screen is dark the problem is in the display path only |
| Nothing | The program does not run | Resume the debugger twice after download, or power cycle the board |

FSP error codes are the values of `fsp_err_t` in `ra/fsp/inc/fsp_common_api.h`. The console prints them
as numbers.

## 1. Serial console

| Symptom | Likely cause | What to do |
|---|---|---|
| No COM port in Device Manager | J-Link driver missing or wrong USB port | Use the debug USB port. Reinstall the J-Link software from the e2 studio installer |
| Port opens, no text | Wrong COM port, or the program is halted in the debugger | Press Resume. Press the reset button of the board and watch for the banner that starts with `====` |
| Unreadable characters | Wrong baud rate | 115200 baud, 8N1 |
| Text stops after a few lines | Program stopped in a fault or in `board_fatal` | Look at the red LED |
| Still nothing | The console UART is SCI9. Its pins are set in the Pins tab of `configuration.xml` | Compare the SCI9 pins with the Renesas `sci_b_uart` example for the EK-RA8D1 |

## 2. Display

| Symptom | Likely cause | What to do |
|---|---|---|
| Console says `Display: driver call failed` | `R_GLCDC_Open` or `R_GLCDC_Start` returned an error | The FSP error number is printed. Break in `lcd_init` in `src/board/lcd.c` and step over the two calls |
| Console says `Display: a panel set-up command was not confirmed`, or the STATUS page shows `panel set-up: timeout` | A DSI command of the set-up table was not confirmed within 100 ms. The application carries on, because the picture can be right all the same | Check that the LCD board sits firmly on J58. The count of link errors is on the STATUS page. In the debugger, break in `dsi_command` in `src/board/lcd.c` and look at `tx_status` in `lcd_dsi_callback` |
| `link errors` on the STATUS page above zero | The DSI host reported a failed command sequence | The failure bits are listed at `LCD_DSI_FAILURE_BITS` in `lcd.c`. Seating of the LCD board first |
| Console reports the display as fine, screen is dark | Backlight off, or the panel did not accept the set-up table | The backlight pin is `LCD_PIN_BACKLIGHT` in `lcd.c`. Measure it. Then check the reset pin `LCD_PIN_RESET` |
| Picture is there, colours are wrong | Colour order | Open the LCD page of the bring-up project. The bars are labelled. If red and blue are swapped, the fix is the colour order of the GLCDC output in `configuration.xml` |
| Picture is shifted, split or rolls | Display timing | The porch values in the GLCDC module of `configuration.xml` must match the Renesas `mipi_dsi` example |
| Fine horizontal tearing or short flashes of old content | Buffer swap timing | `lcd_present` in `lcd.c`. Print `board_driver_error()` to see if `R_GLCDC_BufferChange` fails |
| Random blocks of old content that change when the cache is switched off | Cache cleaning | CAMERA page, button DATA CACHE. If the effect disappears with the cache off, check `board_cache_clean` in `lcd_present` |

## 3. Touch

| Symptom | Likely cause | What to do |
|---|---|---|
| `Touch: no answer on I2C` | Controller not reset correctly or the LCD board is not seated | The STATUS page lists the I2C addresses that answered. 0x14 or 0x5D is the touch controller. If neither answers, check the reset sequence `panel_reset` in `lcd.c` |
| Touch works but left and right are swapped | Panel variant with a mirrored axis | Set `TOUCH_FLIP_X` to 1 at the top of `src/board/touch.c`. `TOUCH_FLIP_Y` and `TOUCH_SWAP_XY` exist for the other cases. The TOUCH page shows the result at once |
| Touch position is scaled wrong | The controller reports another resolution than 480 x 854 | The TOUCH page shows the range the controller reports. `to_pixels` in `touch.c` scales with it |
| Touch reacts once and then freezes | The report is not acknowledged | `touch_read` writes 0 to register 0x814E after each report. Check the return value of that write |

Every screen can be operated without touch. Button S2 changes the page or mode, and the console keys
listed in each README do the rest.

## 4. SDRAM

| Symptom | Likely cause | What to do |
|---|---|---|
| `SDRAM: upper 32 MB mirror the lower 32 MB` | The memory is smaller than expected or an address line is not driven | Check SW1-7. Run the MEMORY page test for details |
| Address line test fails | One address line stuck or shared with another function | The mask on the console has one bit per failing address bit. Check SW1 against [01_hardware_setup.md](01_hardware_setup.md) |
| Pattern test reports wrong words | Timing or signal quality | The SDRAM timing values are BSP properties in `configuration.xml`, copied from the Renesas examples. Then open the Pins tab and check the drive capacity of the SDRAM pins. All of them must be "H" and the clock `SDRAM_SDCLK` (PA09) "HH", as in the Renesas `sdram` example |
| Noise or wrong colours on the screen, or errors in data bits 7 and 15 only | Drive capacity of single SDRAM pins | Same check. PA00 is D7, PA08 is D15, PA10 is DQM0, P307 and P308 are A8 and A9 |
| Hard fault very early, before any console output | SDRAM not initialised or SW1-7 OFF | Break in `R_BSP_WarmStart` in `src/hal_entry.c` |

## 5. Camera

| Symptom | Likely cause | What to do |
|---|---|---|
| `Camera: no answer on I2C` | Board not on J59, SW1-3 OFF, or no clock on the sensor | Check the seating and SW1-3. Measure 24 MHz on the camera clock pin (GPT3 output) |
| `unexpected chip id` | Another sensor is fitted | The id is printed. The register tables in `src/board/ov3640_tables.h` are for the OV3640 only |
| `register mismatches` above zero | A register did not read back as written | Some sensor registers are write-only or self-clearing, so a small count can be harmless. The picture decides |
| Sensor found, frame counter stays at 0 | No sync signals reach the capture unit | SW1-3. Then the sync polarity settings of the CEU module in `configuration.xml` |
| Frame counter runs, `Capture errors` grow | The capture unit lost data (overflow) or a frame started before the last one was complete | The line `Sync events` on the CAMERA page shows the kinds of all events so far. The bits are the `ceu_event_t` values in `r_ceu.h`. 0x00010000 is an overflow, 0x00100000 a VD error |
| `Sync events` counts up fast and the picture is fine | The sync supervision of the capture unit compares the sensor timing with the picture size. A sensor line with its blanking is longer, so "HD missing" (0x01000000) and "VD missing" (0x02000000) can be normal | Nothing has to be done. To get rid of the interrupts, open the CEU module in `configuration.xml` and disable the two interrupts for a missing HD and a missing VD |
| Picture is green and purple | Byte order in the buffer is not `Cb, Y0, Cr, Y1` | Switch on TEST PATTERN on the CAMERA page. The eight boxes show how far each bar is from the expected colour. Then try the byte swap setting of the CEU module |
| Picture has stale stripes that disappear with DATA CACHE off | Cache invalidation | `camera_acquire` in `src/board/camera.c` |
| Picture stops for a second now and then, the second number of `Capture errors / restarts` counts up | No frame ended for one second, so the capture unit was closed and opened again | Note what the board was doing. The restart keeps the application alive but the cause is worth finding. The kinds of events in the line below are the first hint |

## 6. Applications

| Symptom | Likely cause | What to do |
|---|---|---|
| `Helium self-test: FAIL (mask ...)` in the vision lab | A Helium kernel differs from its scalar twin on this chip | The application keeps using the scalar kernels. The mask says which kernel (bits in `common/vision/filters.h`). This would be a real bug in a kernel, please keep the mask |
| `Engine self-test: scalar WRONG` | The network arithmetic or the model data is damaged | Rebuild from a clean project. If it stays, compare with the PC tests in `host/` |
| `Engine self-test: ... Helium WRONG` | A Helium network kernel differs on this chip | The application falls back to the scalar kernels and says so on the screen |
| Person detector answers "person" for everything | Exposure or framing | The small picture on the screen shows what the network sees. Check it against the two stored test pictures (button SOURCE) |
| Digit recogniser is unsure about good drawings | The stroke picture differs from MNIST style | The small "network input" picture shows what the network gets. Compare it with the stored digits (button STORED) |
| Low frame rate | Normal for the heavier modes | The timing lines on the screen show which stage takes the time |

## Hard fault

The fault handler in `src/board/fault.c` prints a report like this and then blinks the red LED slowly.

```
*** HARD FAULT ***
CFSR 0x00000400  HFSR 0x40000000  EXC_RETURN 0xFFFFFFF9
bus error at address 0x6C000000
pc   0x0200A2F4  lr   0x0200A2C1  xpsr 0x61000000
```

| Line | Meaning |
|---|---|
| `bus error at address ...` | The address that was read or written. 0x68000000 and above is SDRAM |
| `memory access violation at address ...` | The same for a protected region |
| `stack overflow` | The main stack is too small. Increase "Main stack size" in the BSP tab of `configuration.xml`. It is 0x8000 bytes |
| `division by zero`, `invalid instruction` | As they say |
| `pc` | The instruction that failed. Look it up in `Debug/<project>.map` or type `info symbol 0x...` in the Debugger Console |

The addresses in the example above are made up.

## When nothing here fits

1. Run the bring-up project and save the complete console output.
2. Switch off the data cache with the DATA CACHE button and see if the behaviour changes. That separates
   cache problems from everything else.
3. Compare `configuration.xml` in the FSP editor with the Renesas example for the failing part. The
   examples for this kit are in the repository `renesas/ra-fsp-examples` under
   `example_projects/ek_ra8d1` (`mipi_dsi`, `ceu`, `sci_b_uart`).
