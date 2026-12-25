# Lessons learnt

Notes from building the four projects, grouped by topic. Each note says what the point is and where the
code that shows it can be found.

## A. The FSP and e2 studio

**1. The generator owns part of the project.** `ra`, `ra_gen` and `ra_cfg` are written by "Generate
Project Content" and must never be edited. Less obvious is that the generator also writes an empty
`src/hal_entry.c` whenever that file is missing. The entry file of this code first lived in a sub folder.
The result was a second, generated `hal_entry` and a link error. The entry file now sits exactly where
the generator expects it (`common/hal_entry.c`, copied to `src/hal_entry.c`).

**2. Treat `configuration.xml` as generated source.** All four projects share one FSP configuration. It
is produced by `tools/gen_config.py` from a configuration of the Renesas examples, so every change to it
is written down in a script. The C code names its callbacks exactly as the configuration does, and
`common/board/lcd.c` stops the build with `#error` if the configured layer size is not 480 x 854 RGB565.
A mismatch between configuration and code then fails at compile time and not on the bench.

**3. A borrowed pin table is only as complete as the code that came with it.** The pin table of these
projects comes from the Renesas quickstart. Six SDRAM pins in it, the clock among them, have a weaker
drive strength than in the Renesas SDRAM example. The quickstart does not mind, because its own SDRAM
code sets every SDRAM pin again at run time. The projects here call `R_BSP_SdramInit`, which leaves the
pins alone, so the 120 MHz SDRAM clock would have left the chip on a pin set to low drive. No compiler
and no simulator can see that. A review that compared every SDRAM pin with three Renesas configurations
found it before the first run. `tools/gen_config.py` now sets the values of the SDRAM example. The rule
for the next time is to check each part of a borrowed configuration against a project that uses that
part in the same way.

**4. External RAM must be alive before C starts using it.** The SDRAM controller is started in
`R_BSP_WarmStart(BSP_WARM_START_POST_C)`. Doing it later, in the application, works only as long as
nothing in external memory is touched before, and that is easy to break by accident.

**5. The default warning set of an RA project is strict, and that is useful.** The projects compile with
`-Wconversion`, `-Wshadow`, `-Waggregate-return` and `-Wmissing-declarations` among others. Consequences
for the code style here are explicit casts at every narrowing, a prototype for every non-static function
and no function that returns a struct. One trap is that `uint32_t` is `unsigned long` with this compiler,
so a `%u` format needs an `(unsigned)` cast. All code builds with zero warnings under these flags.

**6. A small formatter beats pulling in stdio.** `common/util/fmt.c` implements the subset of `printf`
that firmware needs (integers, hex, strings, width and padding) in about 300 lines. Console and screen
text use it. It has no float support on purpose. Percentages are printed from integers scaled by ten.

## B. Display

**7. A MIPI DSI panel is set up in two phases.** The ILI9806E needs more than a hundred set-up commands.
They travel as DSI commands in low power mode, and the DSI host accepts those only before video
transmission starts. The order in `lcd_init` is therefore fixed. Open the GLCDC (which opens DSI and PHY),
reset the panel, send the table, start the GLCDC. Commands sent after the start are refused.

**8. One reset line, two chips.** The panel and the GT911 touch controller share a reset pin. The GT911
looks at its interrupt pin at the moment reset is released and picks its I2C address from the level. The
reset routine in `lcd.c` drives that pin on purpose, and `touch.c` still probes both possible addresses,
because a board revision or a different sequence would otherwise produce a touch panel that looks dead.

**9. Tear-free output needs a handshake with the vertical blanking.** `R_GLCDC_BufferChange` only
requests a new frame buffer address. The hardware takes it over at the next blanking, and a second
request before that is refused with `FSP_ERR_INVALID_UPDATE_TIMING`. `lcd_present` retries on that error
and then waits for the line detect interrupt before the old front buffer is reused as the drawing
surface. Drawing into it earlier would show on the glass.

**10. A wait function must promise "at least".** `board_delay_ms(5)` first waited for five tick
interrupts. The first tick can come right after the call, so the real wait was between 4 and 5 ms. The
panel needs 5 ms between Sleep Out and the next command. The function now waits one tick more. The same
review showed that the Renesas display example waits 6 ms at that place whatever its table says, because
its loop takes the time from the first row of the table. A reference can have slips of its own. What is
proven by "it works on the reference" is the behaviour of that code, and not the intention of its tables.

**11. "It runs" and "everything was confirmed" are two results.** A panel set-up command that is not
confirmed in time is worth a message. It is no reason to stop a program whose display controller is
running. `lcd_init` first returned the result of the set-up table, and the caller halted with the red
LED. Now `lcd_init` says whether frames go out and `lcd_setup_result` says whether the panel confirmed
every command. The DSI interrupt had the same kind of flaw. The host raises one interrupt for "all
actions finished" and another for "all descriptors finished". The first version counted the former as a
link error, so a healthy display would have shown more than a hundred link errors.

**12. Redrawing everything is a valid design at this clock rate.** Every screen is drawn completely in
every frame (immediate mode). No dirty rectangles, no widget state. The cost is a few milliseconds per
frame of memory writes. The gain is that a screen is a straight piece of code and that no stale pixels
can exist.

## C. Camera

**13. The sensor is deaf without a clock.** The OV3640 answers on I2C only while its master clock runs.
`camera_init` starts the 24 MHz timer output first, then releases power down, then reads the chip id. An
"I2C no answer" from a camera is often a missing clock and not a bus problem.

**14. The capture unit takes single frames.** `R_CEU_CaptureStart` captures exactly one frame. Continuous
video comes from restarting the capture in the end-of-frame interrupt. Three buffers make that safe. One
is being written, one holds the newest complete frame, one may be in use by the application. The
interrupt picks the buffer that is neither of the other two.

**15. Do not act on events you have never seen.** The capture unit reports eight kinds of events. The
first version of the driver threw a frame away whenever an event that sounds like an error had occurred
during it. That looks careful, and it could have left the camera without any picture. The FSP derives
the line length it supervises from the picture size. A real sensor line is longer, so "HD missing" may
well fire on every line of a healthy frame. Renesas' two camera projects for this board use every frame
that ends and ignore all other events. The driver now does the same, counts the other events in two
groups and shows them on the CAMERA page. Which of them occur is a question for the board.

**16. Gray is free in YCbCr 4:2:2.** The sensor delivers `Cb, Y0, Cr, Y1`. The brightness of every pixel
is every second byte. All gray scale work (edges, motion, both networks) reads those bytes directly and
never converts colour. Only the colour preview pays for the BT.601 conversion, done in integers with 8
fractional bits.

**17. A 4 to 3 reduction can be exact and cheap.** The 640 x 480 frame becomes 480 x 360 on a 480 pixel
wide screen. Three output pixels come from four input pixels with the weights (3,1), (2,2) and (1,3) in
quarters, in both directions. That is a true area filter, needs only shifts and adds, and looks better
than dropping every fourth pixel.

**18. A sensor test pattern is a wiring test.** The OV3640 can replace the picture with eight colour bars
generated inside the chip. The bring-up project samples the centre of each bar and compares it with the
expected YCbCr values. One screen then proves the eight data lines, the byte order, the sync polarity and
the colour conversion together.

## D. Caches and external memory

**19. The data cache has to be managed by hand where peripherals touch memory.** The GLCDC reads the
frame buffer from SDRAM and does not see data that still sits in the CPU cache, so the buffer is cleaned
before it is shown. The capture unit writes camera frames behind the back of the cache, so the buffer is
invalidated before the CPU reads it. Getting this wrong gives flickering stripes or stale image blocks
that come and go, which looks like a hardware fault. Both rules live in the board layer
(`lcd_present`, `camera_acquire`).

**20. Alignment is part of the cache rules.** Invalidating a cache line throws away everything in that
line. Every SDRAM buffer is aligned to 64 bytes and has a size that is a multiple of 64 so that it never
shares a line with another variable.

**21. "How fast is the kernel" has two answers.** A simple kernel on a 480 x 360 image in SDRAM is
limited by how fast memory can be read and written. The same kernel on a block that fits into the data
cache is limited by the instructions. The benchmark of the vision lab measures both cases side by side
for the scalar and the Helium version of every kernel, so the effect can be seen on the board and is not
guessed. The table in the project README is there to be filled with those numbers.

**22. A memory test should test addressing first.** A pattern test alone can pass on a memory with a
stuck address line, because every cell still stores what was written last. The bring-up project first
writes a marker to each power-of-two address offset and checks that no two of them collide. Then it runs
two inverted patterns over 32 MB.

## E. Helium (M-profile vector extension)

**23. Tail predication removes the clean-up loop.** `vctp8q(n)` produces a mask with the first
`min(n, 16)` lanes active. With predicated load, operation and store the last, partial block runs through
the same instructions as all the others.

```c
while (n > 0U)
{
    mve_pred16_t active = vctp8q(n);
    uint8x16_t   va     = vld1q_z_u8(a, active);
    uint8x16_t   vb     = vld1q_z_u8(b, active);

    vst1q_p_u8(dst, vabdq_x_u8(va, vb, active), active);
    a += 16; b += 16; dst += 16;
    n  = (n > 16U) ? (n - 16U) : 0U;
}
```

In the disassembly of the compiled function the loop body is the mask instruction `vctp.8`, two predicated
loads, `vabdt.u8` and one predicated store, plus the pointer updates. There is no second loop.

**24. Choose the lane width from the intermediate result.** A Sobel gradient of 8 bit pixels needs 11
bits. The Helium Sobel loads 8 pixels widened to 16 bit lanes (`vldrbq_u16`), computes both gradients,
takes absolute values, saturates with `vminq_u16` and stores the low bytes (`vstrbq_u16`). Sixteen pixels
per step would overflow.

**25. A fair baseline must be protected from the compiler.** GCC vectorises simple loops by itself at
`-O2`. The scalar reference functions carry `__attribute__((optimize("no-tree-vectorize")))`, otherwise
the comparison would be Helium against Helium.

**26. Vector code earns its place by a test on the target.** Every Helium kernel has a scalar twin, and
a self-test at start-up compares them on data with awkward lengths (`vis_selftest`, `nn_selftest`). The
Helium path is enabled only after the comparison passed on the chip it runs on. The screens show the
result.

**27. Intrinsics can be tested on a PC.** `common/util/mve_emu.h` contains plain C models of the about
fifty intrinsics used here. With them the kernel sources compile on a PC and run in unit tests under the
address and undefined behaviour sanitizers, against the scalar twins, on thousands of random cases. The
models are a reading of the instruction descriptions and not the real instructions, which is exactly why
note 26 still applies.

**28. Fold constants out of the inner loop.** A quantised layer computes `sum((x + offset) * w)`. For a
1x1 convolution and a dense layer that equals `sum(x * w) + offset * sum(w)`, and the second term is a
constant per output channel. The converter stores it as `bias_folded`. The inner loop then is a single
`vmladavaq_s8` on raw int8 data, sixteen products per instruction. The trick is not valid for a 3x3
convolution with padding, because taps outside the image are skipped. That kernel adds the offset in 16
bit lanes instead.

**29. The saturating doubling multiply is the same operation as the reference arithmetic.**
`vqrdmulhq_s32` computes exactly what TensorFlow Lite calls SaturatingRoundingDoublingHighMul. The second
step, a rounding right shift, maps to `vrshlq_s32` with a negative shift count plus a one line fix for
negative ties. Four output channels are requantised at once.

**30. Tell the compiler what cannot change.** Kernel loops that read layer fields through a pointer and
write results through another pointer force the compiler to reload the fields, because it cannot prove
the two do not overlap. Copying the fields into local variables before the loop removes those loads.

## F. Quantised inference

**31. The int8 scheme in one paragraph.** A real value is `scale * (q - zero_point)`. Weights are
symmetric with one scale per output channel. The bias is a 32 bit integer with scale
`input_scale * weight_scale`, so it adds directly to the sum of products. The factor
`input_scale * weight_scale / output_scale` turns the 32 bit sum into the 8 bit output. It is stored as a
31 bit multiplier and a shift, and no floating point is needed at run time.

**32. Rounding has to match in both steps.** Step one (the doubling high multiply) rounds to nearest with
ties going up. Step two (the rounding right shift) rounds ties away from zero. An engine that rounds
differently is right almost always and wrong by one in rare cases, which is hard to find later. The unit
tests contain known answers for the tie cases of both steps. The first hand calculated expected values
were themselves wrong for negative ties. The C engine and the independent Python implementation agreed
with each other and with the reference formula, and that exposed the mistake in the test.

**33. "The same numbers as the reference" needs the reference's build flags.** TensorFlow Lite Micro can
requantise in two ways. Double rounding is the original scheme. Single rounding does it in one step and
is the default of current TensorFlow Lite Micro. The engine here implements double rounding. Compared
with a double rounding build of TensorFlow Lite Micro, all 231,810 values of all 29 layers are identical
for each of three pictures. Compared with the default build, about one value in six differs, by up to 8
counts, and the decision is the same. A claim of bit exactness is only meaningful together with the mode
it was checked in. Adding single rounding as a second mode is a good exercise. In Helium it is
`vqdmulhq_s32` followed by `vrshlq_s32` with a right shift of at least one bit.

**34. Look at what the test data really is.** The person detection model comes with two example
pictures. The one with a person looks broken in an image viewer. It is stored as the signed 8 bit numbers
the network expects, and a viewer shows them as unsigned. Feeding it through the usual "pixel minus 128"
step gave a weak, wrong looking result (outputs 2 and -3). Reading the test program of TensorFlow Lite
Micro settled it, since it copies the bytes into the input unchanged. With that the outputs are -112 and
110. The second picture, a giraffe, is an ordinary gray picture, and the same test program feeds it
unchanged as well, so the network sees it with the dark and the bright half of the brightness range
swapped. A simple measure showed which file is which: the mean difference between neighbouring pixels is
smaller in the right interpretation. The model file here keeps both ways of feeding the giraffe, one as
a link to the reference implementation and one as a natural picture.

**35. Know the layer zoo of the model.** The first layer of this MobileNet is stored as a depthwise
convolution with one input channel and a depth multiplier of 8. That is an ordinary convolution with
eight filters in disguise. The converter rewrites it, and the engine needs no special case.

**36. A model should carry its own proof.** The generated model file contains inputs and the outputs
that the integer arithmetic must produce. The firmware runs them at start-up through both kernel sets.
"Bit exact" on the screen is a measured statement about the chip in hand.

**37. A reference in a slow language is worth having.** `ml/nn_reference.py` implements the layer
arithmetic in about 160 lines of plain Python. It is far too slow for anything else, and it is the
yardstick for the C engine. `ml/tflite_reader.py` reads the model file format directly, so converting a
model needs neither TensorFlow nor any other package.

## G. Training a small network

**38. A CNN fits into one C file.** `ml/mnist_train.c` holds the forward pass, the backward pass and
gradient descent with momentum for a network with two convolutions and one dense layer, about 670 lines
with comments. Twelve passes over the 60,000 MNIST training pictures take about a minute on a laptop
and reach 99.04 % on the test set.

**39. The gradient of softmax with cross entropy is "probability minus target".** Everything else in the
backward pass is the forward pass run backwards. Pooling passes the gradient only to the element that
won, ReLU passes it only where the output was positive.

**40. Train for the input you will really get.** Finger drawings are not scanned handwriting. Every
training picture is shifted, rotated, scaled and made thicker or thinner at random. The training accuracy
on these distorted pictures is lower than the test accuracy, which shows the distortions make the task
harder and not easier.

**41. Post-training quantisation cost 0.04 percentage points.** The float network scores 99.04 % and the
8 bit network 99.00 % on the 10,000 test pictures, measured with the engine that runs on the board. The
value ranges for the quantisation come from running real pictures through the float network.

**42. Preprocessing is half of the recogniser.** MNIST digits are scaled into a 20 x 20 box, centred by
their centre of mass in a 28 x 28 picture, and drawn with soft strokes two to three pixels wide. The
touch application keeps the finger path as lines and draws it again at 28 x 28 following the same
conventions (`apps/digit_touch/strokes.c`). Scaling the canvas picture down would give hairline strokes
at an arbitrary position, which the network has never seen.

## H. Testing without the board

**43. An interface that can be simulated pays for itself.** Applications see the board only through
`common/board/*.h`. `host/sim/sim.c` implements those headers on a PC with a fake camera scene, a fake
touch panel and a frame buffer that can be saved as a picture. Each application has a scripted scenario
that plays input, checks the reaction and saves screenshots. The pictures in the READMEs come from there.

**44. Sanitizers find what reviews miss.** The memory benchmark of the bring-up project assumed 4 MB of
test memory. The simulator provides 1 MB, and the address sanitizer stopped at the first byte beyond it.
On the board the same code would have worked by luck.

**45. Screenshots are test results too.** Three text lines ran off the edge of the screen. No assertion
would have caught that. Looking at every generated screenshot did.

**46. A second reader with the reference open finds what tests cannot.** After the code was complete,
the board layer and the FSP configuration were read once more against the Renesas projects and the FSP
driver sources, by a reviewer that had not written them. Five findings came out of it, and none of them
could have been found by a unit test, the simulator or the compiler, because all five were differences
between this code and code that is known to work on the board. They are listed in
[07_verification.md](07_verification.md). Where a comparison could be done by a script (pin settings,
register tables) it was, since a script does not get tired at pin 30 of 39.

**47. Know what the PC cannot tell.** The simulator proves logic, layout and arithmetic. It says nothing
about timing, link bring-up, sensor behaviour, cache effects or real Helium instructions. The bring-up
project exists to answer those questions quickly on the board, one component at a time, with a clear
message for every failure.

## Bugs found on the way

The first eight were found by running code on a PC. The last five were found by reading, before any run
on the board. They were fixed before the first download, so their effect on the hardware remains a
prediction.

| Symptom | Cause | Found by |
|---|---|---|
| Link error, `multiple definition of hal_entry` | The FSP generator recreated `src/hal_entry.c` because the real one was in a sub folder | First full e2 studio build |
| Histogram equalisation produced a table that went down and up | Levels darker than the darkest pixel kept their old value | Unit test that checks the table never decreases |
| Out of bounds write in the memory benchmark | Fixed test size larger than the available test memory | Address sanitizer in the simulator |
| Person picture classified with low confidence | That test picture is stored as signed input values, not as pixels | A result that was too weak to be believed, then reading the upstream test |
| Expected values of the rounding test were wrong | Negative ties round up in step one, not away from zero | Comparison with the Python reference |
| Converter refused the model | First layer is a depthwise convolution with depth multiplier 8 | Explicit check in the converter |
| Second start of an application in one test run misbehaved | State that `app_init` did not reset | Simulator scenario that restarts the application |
| Text cut off at the screen edge | Lines longer than the screen is wide | Reading the screenshots |
| SDRAM clock pin and five more SDRAM pins at a weak drive strength | Pin table taken from a project that sets these pins in its own code | Review against the Renesas SDRAM example, then a script over all pins |
| The camera could have delivered no frame at all | Frames were discarded on events that may be normal | Review against the Renesas camera projects and the source of the capture driver |
| `board_delay_ms` up to one millisecond short | Ticks counted from an arbitrary moment | Review |
| A lost display set-up command stopped the program although the display ran | The result of the set-up table was returned as the result of the start | Review |
| A healthy display link would have shown link errors | A progress interrupt was counted as a failure | Review against the Renesas display example |

## What the board taught

The first session on the hardware answered most of the open questions. The numbers are in
[08_board_results.md](08_board_results.md).

1. **Vector code does not help when memory is the limit.** Helium is up to nine times faster on data in
   the cache and brings nothing for a full image in the SDRAM. The place of the data matters more than
   the kernel.
2. **Vector code can be slower than plain C.** The digit network loses 11 % with Helium. Its first layer
   has rows of three values, and a vector with eight lanes is mostly empty there.
3. **The slowest part may be outside the program.** The person network could deliver more than 30 results
   per second. The camera delivers about 7.5 frames, so that is the rate.
4. **A check proves only what it measures.** The display check passed with no LCD board connected,
   because it looks at the sending side of the link.
5. **Self-tests with stored results pay off.** Both networks and all vision kernels proved on the chip,
   at every start, that the vector code is exact.

## Still open

1. Where the time of one screen goes in detail (conversion, kernel, drawing, waiting for the vertical
   blanking).
2. The share of each layer type in the person detector with scalar kernels.
3. The recognition rate of the digit project with real finger drawings.
4. Why the camera delivers 7.5 frames per second.
5. Behaviour over long runs, with the capture counters of the CAMERA page.
