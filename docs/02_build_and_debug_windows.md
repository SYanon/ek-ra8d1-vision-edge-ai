# Build and debug on Windows with e2 studio

This guide takes a Windows 11 PC from nothing to a running project with a debugger attached. Follow it
once with `ra8d1_00_bringup`. The other three projects work the same way.

## 1. Tools

| Tool | Version the projects are made for | Where it comes from |
|---|---|---|
| e2 studio with the Flexible Software Package (FSP) | e2 studio 2025-12 with FSP 6.3.0 | The FSP platform installer, release v6.3.0 on the FSP page at github.com/renesas/fsp/releases. The file is named like `setup_fsp_v6_3_0_e2s_v2025-12.exe` |
| GNU Arm compiler | 13.2.1.arm-13-7 | Installed by the platform installer |
| SEGGER J-Link software | The version in the installer | Installed by the platform installer |
| Terminal program | Any | Tera Term or PuTTY, for the serial console |

Choose the quick installation. It installs everything in the table apart from the terminal program.

Check that a compiler is really there. One of the test PCs had an FSP 6.3.0 installation without one, and
the build stopped with `arm-none-eabi-gcc: not found`. If that happens, install the GNU Arm toolchain 13.2
or use the one of another FSP installation, and put its `bin` folder on `PATH` before e2 studio starts.

```bat
set "PATH=C:\path\to\gcc_arm\13.2.rel1\bin;%PATH%"
start "" C:\path\to\e2studio.exe
```

These versions are the ones Renesas lists for its own EK-RA8D1 examples at FSP 6.3.0. See section 8 if a
different FSP version is installed.

## 2. Get the projects onto the PC

Two archives exist. Either one is enough to build.

| Archive | Content |
|---|---|
| `ek_ra8d1_portfolio.zip` | The whole repository. The four projects are in its folder `projects` |
| `ek_ra8d1_e2studio_projects.zip` | Only the four project folders, for a quick import |

Unpack the archive into a folder with a short path, for example `C:\ra8d1`. Short matters. The FSP
generates deeply nested folders and Windows tools still trip over paths longer than 260 characters.

Each of the four folders is a complete e2 studio project.

## 3. Import into e2 studio

1. Start e2 studio. When it asks for a workspace, pick a new empty folder with a short path, for example
   `C:\ws\ra8d1`.
2. Choose **File > Import... > General > Existing Projects into Workspace** and press **Next**.
3. Choose **Select root directory** and browse to the folder that holds the four project folders. In
   the full repository this is the folder `projects`.
4. All four projects appear in the list with a tick. Leave **Copy projects into workspace** unticked to
   work on the files where they are. Press **Finish**.

The projects now show in the Project Explorer. A project contains only `src`, `script`,
`configuration.xml`, a debug launch file, a README with its pictures and the licence texts at this point.
The FSP sources are generated in the next step.

The dialog can also read an archive directly (**Select archive file**). It then copies the projects into
the workspace.

## 4. Generate the FSP files and build

1. Expand `ra8d1_00_bringup` and double click `configuration.xml`. Answer **Yes** when e2 studio offers
   to open the FSP Configuration perspective.
2. Press **Generate Project Content** at the top right of the configuration editor. The folders `ra`,
   `ra_gen` and `ra_cfg` appear in the project.
3. Select the project and choose **Project > Build Project** (the hammer button).

The Console view ends like this.

```
arm-none-eabi-size --format=berkeley "ra8d1_00_bringup.elf"
   text    data     bss     dec     hex filename
  57900      18 3871330 3929248  3bf4a0 ra8d1_00_bringup.elf

Build Finished. 0 errors, 0 warnings.
```

The numbers can differ a little with another FSP version. A clean result has no errors and no warnings.

Reference sizes from complete builds with both versions. Section 5 of
[07_verification.md](07_verification.md) describes them.

| Project | text, data, bss with FSP 6.5.0 | text, data, bss with FSP 6.3.0 |
|---|---|---|
| ra8d1_00_bringup | 58084, 18, 3871338 | 57900, 18, 3871330 |
| ra8d1_01_vision_lab | 50660, 18, 4399058 | 50476, 18, 4399050 |
| ra8d1_02_person_detect | 323844, 18, 3958874 | 323652, 18, 3958866 |
| ra8d1_03_digit_touch | 72580, 18, 3544018 | 72396, 18, 3544010 |

`bss` is large because it counts the frame buffers in the external SDRAM. They are not part of the
download.

## 5. Open the serial console

1. Connect the board as described in [01_hardware_setup.md](01_hardware_setup.md).
2. Open the Windows Device Manager and look under **Ports (COM & LPT)** for **JLink CDC UART Port**.
   Note its COM number.
3. Open that port in the terminal program with 115200 baud, 8 data bits, no parity, 1 stop bit, no flow
   control.

### With the VS Code Serial Monitor

This is how the board test was done. The extension is called **Serial Monitor** and comes from Microsoft.

1. Close every other program that uses the port. Only one program can open it at a time.
2. Choose **View > Terminal** and click the tab **Serial Monitor** in the lower panel.
3. Set the values of this table and press **Start Monitoring**.

| Setting | Value |
|---|---|
| Monitor Mode | Serial |
| View Mode | Text |
| Port | The COM port named JLink CDC UART Port |
| Baud rate | 115200 |
| Line ending | None. The others work too, because the programs ignore them |
| Data bits, stop bits, parity | 8, 1, none |

Commands are single lowercase characters, sent as text. Hex or binary mode is not needed. Type the
character into the input line and press Enter. If the window stays empty, press the RESET button (S3) to
see the start-up text again.

### What the console is good for

The console is worth having open at all times. Every project reports its start-up there, and fatal errors
and CPU faults are explained there even when the display stays dark.

## 6. Download and debug

1. Choose **Run > Debug Configurations...**.
2. Under **Renesas GDB Hardware Debugging** select `ra8d1_00_bringup Debug_Flat` and press **Debug**.
3. Accept the J-Link firmware update if one is offered. Allow the debugger through the Windows firewall
   if asked. Answer **Yes** to the Debug perspective.
4. The program is downloaded and stops at the reset handler. Press **Resume** (F8). It stops again at
   `main`. Press **Resume** once more. The program now runs.

The display shows the status page of the bring-up project and the terminal shows the start-up report. The
project README says what to expect in detail.

To stop a session press **Terminate** (Ctrl+F2). The program stays in flash and starts again at every
power-up without the PC.

### Useful debugger habits for these projects

| Goal | How |
|---|---|
| Stop at the start of the application | Set a breakpoint in `app_init` in `src/app/app.c` before pressing Resume the second time |
| Watch a value while the program runs | Add it to the **Expressions** view and enable **Real-time Refresh**. Good candidates are `s_ms` in `board.c` and `s_frame_count` in `camera.c` |
| Look at a camera frame or the screen | The Memory view at `g_lcd_fb` shows the frame buffer. Pixels are 16 bit RGB565, 480 per row |
| Find the function of a fault address | The fault handler prints `pc`. Open `Debug/<project>.map` and search for the address range, or type `info symbol 0x...` in the Debugger Console |
| Step through code line by line | The Debug build uses `-O2`, so stepping jumps around. For a stepping session set **Project > Properties > C/C++ Build > Settings > Optimization** to `-Og` and rebuild. Timings on the screen are then not representative |
| See why start-up fails before `main` | Set a breakpoint in `R_BSP_WarmStart` in `src/hal_entry.c` |

The file `src/board/fault.c` installs a HardFault handler that prints the fault status registers and the
stacked program counter on the console and then blinks the red LED slowly. A fault is therefore never
silent.

## 7. Working on the code

Two ways of working are possible. Pick one.

**Inside one project.** Edit the files under `src` of the imported project and build. This is the simple
way and it is fine for experiments.

**In the shared folders.** The four projects are assembled from `common/` (shared by all) and
`apps/<name>/` (one application each) of the full repository by the script `tools/mkprojects.py`. To
change something for all projects, edit it in `common/`, run the script and press F5 on the projects in
e2 studio.

```bat
python tools\mkprojects.py
```

The script needs Python 3 and nothing else. It replaces `src`, `README.md`, `images` and `LICENSES` of
every project folder and does not touch what e2 studio generated. Changes made directly under a project's
`src` are overwritten by it, so do not mix the two ways.

## 8. Other FSP versions

**A newer FSP 6 release (6.4.0, 6.5.0 and later).** Open `configuration.xml`. On the **BSP** tab select
the installed version in the **FSP version** field, press **Generate Project Content** and build. This is
how the projects were checked while they were written. Scratch copies were switched to FSP 6.5.0 with the
command line version of the same function and built without errors or warnings.

**FSP 6.0.0 to 6.2.0.** Not tried. An older pack can refuse a configuration file written by a newer
one, so prefer 6.3.0 or later.

**FSP 5.x (for example 5.6.0).** Not supported. A configuration file written for FSP 6 cannot be opened by
the FSP 5 tools, and FSP 6 changed how linker scripts are generated. Install FSP 6.3.0 next to an existing
5.x installation. Every platform installer creates its own folder, so several versions can live side by
side.

## 9. Fallback without e2 studio (RA Smart Configurator and VS Code)

This route was tried only in part. The command line Smart Configurator of FSP 6.3.0 generated the
bring-up project, and the result compiled with GCC 13.2 without warnings. The Smart Configurator returned
exit code 1 all the same, for a reason that was not found. The CMake steps below were not tried.

1. Install the RA Smart Configurator (RASC) for FSP 6.3.0, the Arm GNU toolchain 13.2, CMake, Ninja and
   the Renesas extensions for VS Code.
2. In RASC create a new project for the EK-RA8D1 with the options **Flat (Non-TrustZone) Project**,
   **No RTOS**, toolchain **GCC ARM Embedded** and build system **CMake**.
3. Close RASC. Replace the `configuration.xml` of the new project with the one from a project of this
   repository. Copy the `src` folder of that project over the new `src` folder.
4. Open `configuration.xml` in RASC again and press **Generate Project Content**.
5. Open the folder in VS Code and configure and build it with CMake as the Renesas documentation for
   VS Code describes.

The generated CMake files are expected to collect every C file below `src` and to put `src` on the
include path, which is all this code needs. If a source file or header is not found, look at
`cmake/GeneratedSrc.cmake` first.

## 10. Flashing without a debug session

Every build also writes `Debug/<project>.hex`. It can be programmed with SEGGER J-Flash Lite (device
`R7FA8D1BH`, interface SWD) through the same USB debug port.

J-Link Commander does the same from the command line. Write this into a file `flash.jlink`.

```
connect
r
loadfile C:\ra8d1\projects\ra8d1_00_bringup\Debug\ra8d1_00_bringup.hex
r
g
exit
```

```bat
"C:\Program Files\SEGGER\JLink\JLink.exe" -device R7FA8D1BH -if SWD -speed 4000 -CommandFile flash.jlink
```

The board test used this method with one difference. The hex file also holds four words of option
settings at 0x0300A100 to 0x0300A283. They already had the right values on the test board, so they were
left out of the file. On a board with factory settings the full file should change nothing there either.
Do not start a mass erase and do not change security settings for these projects.

## 11. Building from the command line

e2 studio can build without its window. This is how the tested programs were built.

```bat
e2studioc.exe --launcher.suppressErrors -nosplash ^
  -application org.eclipse.cdt.managedbuilder.core.headlessbuild ^
  -data C:\ws\ra8d1 ^
  -import C:\ra8d1\projects\ra8d1_00_bringup ^
  -cleanBuild ra8d1_00_bringup/Debug
```

`e2studioc.exe` is in the `eclipse` folder of the e2 studio installation. The FSP files are generated on
the way. Import each project once per workspace. Judge the result by the line
`Build Finished. 0 errors, 0 warnings.` and not by the exit code, which was 1 in the test although all
builds were complete.

## Common problems while importing and building

| Symptom | Cause and fix |
|---|---|
| Opening `configuration.xml` reports a missing FSP version or missing packs | The installed FSP is not 6.3.0. See section 8 |
| Hundreds of errors such as `hal_data.h: No such file or directory` | The FSP files were never generated. Do section 4, step 2 |
| `multiple definition of hal_entry` | A second `hal_entry.c` exists. The only one must be `src/hal_entry.c`. The FSP generator recreates an empty one at that place whenever the file is missing, so do not move or rename it |
| The Debug Configurations dialog has no entry for the project | The `.launch` file sits in the project folder. Press F5 on the project. If it still does not show, check that the project is open |
| `Could not connect to J-Link` or `No emulator found` | USB cable in the wrong port, or a charge-only cable. Use the debug port. Check that Device Manager shows a J-Link |
| The download works and then nothing happens | The program waits at the reset handler or at `main`. Press Resume twice |
| A download error that mentions device lifecycle, security or TrustZone | The MCU holds settings from an earlier secure project. Start **Renesas Device Partition Manager** in e2 studio and initialise the device back to factory default |
| Build path errors or files that cannot be created | The workspace path is too long. Move the workspace and the projects closer to the drive root |

Problems that appear once the program runs are covered in [05_troubleshooting.md](05_troubleshooting.md).
