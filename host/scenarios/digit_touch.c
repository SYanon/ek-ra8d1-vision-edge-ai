/*
 * Scenario for apps/digit_touch: draws every digit with a simulated finger and checks the answer.
 *
 * The shapes below are simple line drawings, not handwriting. They test the whole chain: touch points,
 * stroke redraw at 28 x 28, network, result.
 */
#include "scenario.h"

typedef struct
{
    int count;                         /* points, a negative x lifts the finger */
    int xy[24][2];                     /* in a 100 x 140 box                    */
} shape_t;

static const shape_t s_shapes[10] =
{
    {13, {{50, 0}, {25, 12}, {10, 40}, {8, 75}, {14, 110}, {32, 134}, {52, 140}, {74, 130}, {90, 100}, {92, 62},
          {84, 26}, {68, 6}, {50, 0}}},
    {2,  {{50, 0}, {50, 140}}},
    {8,  {{12, 32}, {28, 8}, {55, 0}, {80, 12}, {88, 38}, {72, 70}, {12, 138}, {95, 138}}},
    {9,  {{14, 12}, {50, 0}, {84, 20}, {80, 50}, {45, 66}, {82, 84}, {88, 114}, {56, 140}, {14, 128}}},
    {6,  {{28, 0}, {14, 82}, {92, 82}, {-1, -1}, {70, 30}, {70, 140}}},
    {9,  {{86, 0}, {26, 0}, {20, 58}, {54, 50}, {84, 68}, {88, 106}, {62, 138}, {30, 138}, {12, 122}}},
    {11, {{76, 4}, {46, 30}, {24, 68}, {18, 104}, {34, 134}, {60, 138}, {82, 116}, {78, 88}, {56, 76}, {32, 86},
          {20, 104}}},
    {3,  {{10, 0}, {90, 0}, {40, 140}}},
    {13, {{50, 66}, {22, 48}, {18, 22}, {38, 2}, {62, 2}, {82, 22}, {78, 48}, {50, 66}, {20, 90}, {18, 118},
          {50, 140}, {82, 118}, {80, 90}}},
    {10, {{82, 46}, {60, 64}, {36, 60}, {20, 36}, {34, 8}, {62, 2}, {82, 24}, {82, 46}, {80, 92}, {72, 140}}}
};

static void draw_shape (const shape_t * shape)
{
    bool down = false;

    for (int i = 0; i < shape->count; i++)
    {
        if (shape->xy[i][0] < 0)
        {
            sim_touch(false, 0, 0);
            frames(2);
            down = false;
            continue;
        }

        /* The box is drawn 2.5 times enlarged, somewhere in the canvas. */
        int x = 110 + ((shape->xy[i][0] * 5) / 2);
        int y = 100 + ((shape->xy[i][1] * 5) / 2);

        if (down)
        {
            int px = 110 + ((shape->xy[i - 1][0] * 5) / 2);
            int py = 100 + ((shape->xy[i - 1][1] * 5) / 2);

            drag(px, py, x, y, 6, false);
        }
        else
        {
            sim_touch(true, x, y);
            frames(1);
            down = true;
        }
    }

    sim_touch(false, 0, 0);
    frames(2);
}

int main (int argc, char ** argv)
{
    char name[32];
    char want[32];
    int  right = 0;

    scenario_begin("scenario digit_touch", argc, argv);
    EXPECT_CONSOLE("Engine self-test on 10 stored digits: scalar OK, Helium OK");
    frames(5);
    shot("digit_0_empty");

    for (int d = 0; d < 10; d++)
    {
        size_t before = strlen(sim_console_output());

        sim_button_press(0);           /* S1: clear */
        frames(2);
        draw_shape(&s_shapes[d]);

        snprintf(want, sizeof(want), "Recognised: %d ", d);

        /* Only the output of this drawing counts, and of that the last line (after the last finger lift). */
        const char * said = sim_console_output() + before;
        const char * last = NULL;

        for (const char * p = strstr(said, "Recognised: "); NULL != p; p = strstr(p + 1, "Recognised: "))
        {
            last = p;
        }

        bool ok = (NULL != last) && (0 == strncmp(last, want, strlen(want)));

        right += ok ? 1 : 0;
        int length = 0;

        while ((NULL != last) && ('\0' != last[length]) && ('\n' != last[length]))
        {
            length++;
        }

        printf("  drew %d -> %.*s%s\n", d, length, (NULL != last) ? last : "", ok ? "" : "    <-- wrong");

        snprintf(name, sizeof(name), "digit_%d", d);
        if ((2 == d) || (4 == d) || (7 == d) || (8 == d))
        {
            shot(name);
        }
    }

    printf("  %d of 10 line drawings recognised\n", right);
    EXPECT(right >= 8);

    /* S2 shows the stored MNIST pictures: these must all be right. */
    for (int d = 0; d < 10; d++)
    {
        sim_button_press(1);
        frames(2);
        snprintf(want, sizeof(want), "Stored MNIST digit: %d ", d);
        EXPECT_CONSOLE(want);
    }

    shot("digit_stored");

    return scenario_end();
}
