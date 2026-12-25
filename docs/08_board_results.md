# Results on the real board

All four projects ran on one EK-RA8D1 on 25 December 2026. This page holds the measured numbers, how
they were taken, and what was not measured.

## Test set-up

| Item | Value |
|---|---|
| Board | EK-RA8D1 with the MIPI LCD board on J58, powered and debugged through DEBUG1 (J10) |
| Camera | OV3640 board, connected to J59 with loose wires of about 15 cm |
| Switch SW1 | SW1-3 and SW1-7 ON, all others OFF |
| Build | e2 studio 2025-12, FSP 6.3.0, GCC 13.2.1.arm-13-7, Debug configuration with `-O2` |
| Download | SEGGER J-Link Commander V9.74 through the on-board J-Link. Every download was read back and verified |
| Console | VS Code Serial Monitor, 115200 baud, 8N1 |

Only one board was used. Lighting and camera distance were not controlled.

## Summary

| Project | Result on the board |
|---|---|
| `ra8d1_00_bringup` | All five start-up checks pass. LEDs, buttons, LCD pages, touch and live camera picture work |
| `ra8d1_01_vision_lab` | Helium self-test passes. All functions work |
| `ra8d1_02_person_detect` | Self-test exact for scalar and Helium kernels. Live detection works |
| `ra8d1_03_digit_touch` | Self-test exact for scalar and Helium kernels. Digits drawn by finger are recognised |

The statements about pictures, LEDs and buttons are the observations of the person at the board.

## Bring-up

Start-up report with LCD and camera connected.

```
[INFO] Console    SCI9 on the J-Link USB port, 115200 8N1
[INFO] Firmware   FSP 6.3.0, built Dec 24 2026
[PASS] CPU clock  480 MHz, data cache on
[PASS] SDRAM      64 MB at 0x68000000, both halves answer
[PASS] Display    480 x 854 MIPI DSI, 0 link errors
[PASS] Touch      GT911 fw 0x1060 at 0x14, 480 x 854
[PASS] Camera     OV3640 id 0x364C, 0 register mismatches
[INFO] I2C bus    2 device(s): 0x14 0x3C
```

Memory test over 32 MB, one run, taken before the LCD and camera boards were connected.

| Test | Result |
|---|---|
| Address lines | PASS |
| Pattern A and pattern B | 0 wrong words |
| Data cache on | Write 107.4 MB/s, read 93.9 MB/s |
| Data cache off | Write 106.8 MB/s, read 24.2 MB/s |

**A limit of the display check.** The first run was made without any LCD board, and the display line
still said PASS. The check shows that the MIPI output started without errors. It does not detect a panel.
A picture has to be confirmed by eye.

Camera page with the sensor test pattern on and the data cache off, read from
[a photo of the screen](photos/bringup.jpg).

| Item | Value |
|---|---|
| Test pattern | PASS, largest colour difference 3, limit 8 |
| Capture errors and restarts | 0 and 0 after about 1300 frames |
| Sync events | Kinds 0x01000000, which is "HD missing" only |
| Frames from the sensor | 3.9 per second with the data cache off |

The sync events confirm what the review of the camera driver expected. The capture unit reports "HD
missing" while the picture is fine, so a driver must not discard frames because of it.

## Vision lab benchmark

Three runs. The table shows the median of each value and the gain computed from the medians. The firmware
cuts its gain column after one digit, so the console shows slightly smaller numbers.

| Kernel | Camera image in SDRAM, scalar (us) | Helium (us) | Gain | 64 x 48 block in cache, scalar (ns) | Helium (ns) | Gain |
|---|---|---|---|---|---|---|
| absdiff | 8510 | 8114 | 1.05 | 44,880 | 4900 | 9.16 |
| threshold | 7115 | 6098 | 1.17 | 38,490 | 5680 | 6.78 |
| sum | 1592 | 1815 | 0.88 | 12,880 | 2870 | 4.49 |
| count | 1586 | 1651 | 0.96 | 19,280 | 11,680 | 1.65 |
| sobel 3x3 | 8239 | 8491 | 0.97 | 109,810 | 49,610 | 2.21 |

Helium gives a clear gain when the data is in the cache. On the full image in the SDRAM the gain is
gone. The simple kernels were expected to behave this way. Sobel was expected to keep more of its gain,
and it did not. The likely reason is that the time is set by the SDRAM. Scaled up from the cached block,
the Helium Sobel would need about 2.8 ms for the camera image, and it took 8.5 ms.

This points to the next improvement, which is to copy strips of the image into internal RAM and run the
kernels there.

## Person detection

The times were read from the variables of the running program through the debugger, three times at an
interval of about six seconds, with live camera input.

| Measurement | Value |
|---|---|
| One inference, scalar kernels | 86.3 ms |
| One inference, Helium kernels | 26.5 ms |
| Helium speed-up | 3.26 |
| Inferences per second with the camera | 7.4 |
| Camera frames per second | About 7.5 |
| Screen updates per second | 18.7 |
| Capture faults | 0 in 1361 frames |

The camera sets the pace here. An inference of 26.5 ms would allow more than 30 results per second, and
the camera delivers about 7.5 frames. Why the sensor runs at this rate was not examined. The frame rate
was derived from the frame counter and the 60 Hz vertical sync counter.

Time per layer type with Helium kernels.

| Layers | Time | Share |
|---|---|---|
| First convolution, layer 0 | 6.1 ms | 23 % |
| 13 depthwise layers | 8.8 ms | 33 % |
| 14 layers of type 1 x 1 | 11.5 ms | 44 % |
| Average pooling | 0.05 ms | Below 1 % |

Layer 0 is the slowest single layer. The scalar time per layer was not recorded.

## Digit recogniser

| Measurement | Value |
|---|---|
| One inference, scalar kernels | 4.73 ms |
| One inference, Helium kernels | 5.26 ms |
| Self-test, 10 stored digits | Exact with both kernel sets |

**Helium is about 11 % slower than scalar code in this network.** The likely cause is in `conv_helium`.
It works on one kernel row at a time with room for eight values. The first layer has one input channel,
so a row holds three values and most of the vector stays empty, while the overhead of every loop pass
remains. The person network shows the same function as its slowest layer. This explanation comes from
reading the code and has not been confirmed with a profile.

Digits drawn by finger were recognised with 85 to 100 % probability in the recorded session. The number
of correct answers out of ten was not counted.

## Not measured

1. Long runs. No test ran for ten minutes or longer on purpose.
2. The capture counters over a long run, and a direct comparison of the picture with the data cache on
   and off.
3. Recognition rate for hand drawn digits and for persons under controlled conditions.
4. The time per layer with scalar kernels.
5. Power consumption.
6. A second board.
