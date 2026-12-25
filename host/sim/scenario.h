/*
 * scenario.h - helpers for the scripted application runs in host/scenarios
 *
 * A scenario is a small main() that starts one application in the simulator,
 * plays input (touch, buttons, console keys, camera scenes), checks what the
 * application did and saves screenshots.
 */
#ifndef SIM_SCENARIO_H
#define SIM_SCENARIO_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/app.h"
#include "sim.h"

static const char * g_shot_dir = ".";
static int          g_checks;
static int          g_failures;

#define SCENARIO_UNUSED    __attribute__((unused))

#define EXPECT(cond)                                                         \
    do                                                                       \
    {                                                                        \
        g_checks++;                                                          \
        if (!(cond))                                                         \
        {                                                                    \
            g_failures++;                                                    \
            printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);         \
        }                                                                    \
    } while (0)

/* True if the application has printed the text on the console so far. */
#define EXPECT_CONSOLE(text)    EXPECT(NULL != strstr(sim_console_output(), (text)))

SCENARIO_UNUSED static void frames (int count)
{
    for (int i = 0; i < count; i++)
    {
        app_step();
    }
}

/* Finger down, a few frames, finger up. */
SCENARIO_UNUSED static void tap (int x, int y)
{
    sim_touch(true, x, y);
    frames(3);
    sim_touch(false, x, y);
    frames(3);
}

/* Moves a finger along a straight line, one step per frame. The finger stays down unless lift is true. */
SCENARIO_UNUSED static void drag (int x0, int y0, int x1, int y1, int steps, bool lift)
{
    for (int i = 0; i <= steps; i++)
    {
        sim_touch(true, x0 + (((x1 - x0) * i) / steps), y0 + (((y1 - y0) * i) / steps));
        frames(1);
    }

    if (lift)
    {
        sim_touch(false, x1, y1);
        frames(2);
    }
}

SCENARIO_UNUSED static void shot (const char * name)
{
    char path[512];

    snprintf(path, sizeof(path), "%s/%s.ppm", g_shot_dir, name);
    if (0 != sim_lcd_save_ppm(path))
    {
        printf("  cannot write %s\n", path);
        g_failures++;
    }
}

SCENARIO_UNUSED static void scenario_begin (const char * name, int argc, char ** argv)
{
    if (argc > 1)
    {
        g_shot_dir = argv[1];
    }

    printf("%s\n", name);
    sim_reset();
    app_init();
}

SCENARIO_UNUSED static int scenario_end (void)
{
    /* SIM_CONSOLE=1 in the environment shows what the application wrote to its serial console. */
    if (NULL != getenv("SIM_CONSOLE"))
    {
        printf("---- console output ----\n%s\n---- end of console output ----\n", sim_console_output());
    }

    printf("  %d checks, %d failures\n", g_checks, g_failures);

    return (0 == g_failures) ? 0 : 1;
}

#endif
