/*
 * Scenario for apps/bringup: visits every page, runs the memory test and the camera test pattern check.
 */
#include "scenario.h"

#define TAB_Y    (826)                 /* inside the tab row at the bottom */

int main (int argc, char ** argv)
{
    scenario_begin("scenario bringup", argc, argv);

    frames(70);                        /* a little more than one simulated second */
    EXPECT_CONSOLE("[PASS] SDRAM");
    EXPECT_CONSOLE("[PASS] Display");
    EXPECT_CONSOLE("[PASS] Touch");
    EXPECT_CONSOLE("[PASS] Camera");
    EXPECT_CONSOLE("ALL CHECKS PASSED");
    EXPECT(sim_led_state(1));          /* green on */
    EXPECT(!sim_led_state(2));         /* red off  */
    shot("bringup_1_status");

    /* S1 toggles the red LED. */
    sim_button_press(0);
    frames(2);
    EXPECT(sim_led_state(2));
    sim_button_press(0);
    frames(2);
    EXPECT(!sim_led_state(2));

    tap(48 + 96, TAB_Y);               /* LCD */
    frames(2);
    shot("bringup_2_lcd_bars");
    tap(240, 300);
    shot("bringup_3_lcd_geometry");
    tap(240, 300);
    shot("bringup_4_lcd_red");
    for (int i = 0; i < 5; i++)
    {
        tap(240, 300);                 /* green, blue, white, black, back to the bars */
    }

    tap(48 + (2 * 96), TAB_Y);         /* TOUCH */
    drag(60, 300, 420, 420, 40, false);
    drag(420, 420, 200, 700, 40, false);
    shot("bringup_5_touch");
    sim_touch(false, 0, 0);
    frames(2);

    tap(48 + (3 * 96), TAB_Y);         /* MEMORY */
    tap(240, 130);                     /* RUN */
    frames(120);
    EXPECT_CONSOLE("address lines: PASS");
    EXPECT_CONSOLE("pattern A: PASS, 0 wrong words");
    EXPECT_CONSOLE("pattern B: PASS, 0 wrong words");
    shot("bringup_6_memory");

    tap(48 + (4 * 96), TAB_Y);         /* CAMERA */
    frames(150);                       /* long enough for the frame rate display to settle */
    shot("bringup_7_camera");
    tap(120, 694);                     /* TEST PATTERN */
    frames(30);
    EXPECT_CONSOLE("Camera test pattern on: ok");
    shot("bringup_8_camera_pattern");

    /* Console keys work as well. */
    sim_console_input("1");
    frames(2);
    EXPECT_CONSOLE("Page STATUS");

    /* A kit without camera and touch must still come up and say what is missing. */
    sim_reset();
    sim_camera_present(false);
    app_init();
    frames(5);
    EXPECT_CONSOLE("[FAIL] Camera");
    EXPECT(sim_led_state(2));

    return scenario_end();
}
