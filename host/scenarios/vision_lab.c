/*
 * Scenario for apps/vision_lab: every mode once, Helium on and off, the benchmark.
 */
#include "scenario.h"

static void mode (int index)
{
    tap(8 + ((index % 4) * 118) + 55, 408 + ((index / 4) * 46) + 20);
    frames(20);
}

int main (int argc, char ** argv)
{
    scenario_begin("scenario vision_lab", argc, argv);

    EXPECT_CONSOLE("Helium self-test: PASS");
    EXPECT(sim_led_state(1));          /* green = Helium kernels in use */
    frames(40);
    shot("vision_1_color");

    mode(2);
    EXPECT_CONSOLE("Mode EDGES");
    shot("vision_2_edges");
    mode(3);
    shot("vision_3_outline");
    mode(4);
    shot("vision_4_threshold");
    mode(5);
    frames(20);
    shot("vision_5_motion");
    mode(6);
    shot("vision_6_equalize");
    mode(7);
    shot("vision_7_heat");

    /* S1 switches to the scalar kernels and back. */
    sim_button_press(0);
    frames(3);
    EXPECT_CONSOLE("Kernels: scalar");
    EXPECT(!sim_led_state(1));
    sim_button_press(0);
    frames(3);
    EXPECT(sim_led_state(1));

    mode(2);
    tap(362 + 55, 520);                /* BENCHMARK */
    frames(5);
    EXPECT_CONSOLE("Kernel benchmark");
    EXPECT_CONSOLE("sobel 3x3");
    shot("vision_8_benchmark");

    /* Without a camera the application explains what to check. */
    sim_reset();
    sim_camera_present(false);
    app_init();
    frames(5);
    EXPECT_CONSOLE("Camera:");
    shot("vision_9_no_camera");

    return scenario_end();
}
