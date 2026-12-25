/*
 * 03_digit_touch - handwritten digit recognition on the touch panel
 *
 * Draw a digit with a finger. The strokes are redrawn as a 28 x 28 picture
 * in the style of the MNIST data set and classified by a small CNN (two
 * convolutions, two pooling steps, one dense layer, 8 bit quantised). The
 * network was trained with the plain C program ml/mnist_train.c and reaches
 * 99.0 % on the MNIST test set after quantisation. It runs on the inference
 * engine in common/nn, with scalar or Helium kernels.
 *
 *   S1  clear        S2  next stored MNIST digit (works without the touch panel)
 *   console keys: c clear, h Helium on/off, d next stored digit
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "appkit/appkit.h"
#include "board/app.h"
#include "board/board.h"
#include "board/console.h"
#include "board/lcd.h"
#include "model_digits.h"
#include "nn/nn.h"
#include "strokes.h"
#include "util/fmt.h"

#define CANVAS_X         (16)
#define CANVAS_Y         (48)
#define CANVAS_SIZE      (448)
#define PEN_RADIUS       (7)
#define NEW_DIGIT_MS     (1500U)       /* a touch after this pause starts a new digit */

static strokes_t s_strokes;
static uint8_t   s_image[STROKES_IMAGE_SIZE * STROKES_IMAGE_SIZE];
static int8_t    s_arena[MODEL_DIGITS_ARENA_BYTES];

static bool      s_touch_ok;
static bool      s_dirty;              /* the strokes changed since the last inference */
static bool      s_have_result;
static bool      s_showing_stored;     /* the picture is a stored MNIST digit, not a drawing */
static int       s_stored_index;
static int       s_digit;
static float     s_prob[10];
static uint32_t  s_selftest;
static nn_impl_t s_impl;
static uint32_t  s_time_us[2];
static uint32_t  s_last_lift_ms;

/*******************************************************************************************************************
 * Inference
 ******************************************************************************************************************/

static void classify (void)
{
    int8_t   input[STROKES_IMAGE_SIZE * STROKES_IMAGE_SIZE];
    uint32_t t0;

    /* Gray value 0..255 to network input: q = pixel - 128 (input scale 1/255, zero point -128). */
    for (int i = 0; i < (STROKES_IMAGE_SIZE * STROKES_IMAGE_SIZE); i++)
    {
        input[i] = (int8_t) ((int) s_image[i] - 128);
    }

    t0 = board_micros();

    const int8_t * out = nn_run(&g_model_digits, input, s_arena, s_impl, NULL);

    s_time_us[s_impl] = board_micros() - t0;
    nn_softmax(&g_model_digits, out, s_prob);

    s_digit = 0;
    for (int d = 1; d < 10; d++)
    {
        if (s_prob[d] > s_prob[s_digit])
        {
            s_digit = d;
        }
    }

    s_have_result = true;
}

static void report (const char * what)
{
    uint32_t percent_x10 = (uint32_t) ((s_prob[s_digit] * 1000.0f) + 0.5f);

    console_printf("%s: %d  (%u.%u %%, %u us)\n", what, s_digit, (unsigned) (percent_x10 / 10U),
                   (unsigned) (percent_x10 % 10U), (unsigned) s_time_us[s_impl]);
}

static void clear_all (void)
{
    strokes_clear(&s_strokes);
    memset(s_image, 0, sizeof(s_image));
    s_have_result    = false;
    s_showing_stored = false;
    s_dirty          = false;
}

/* Shows one of the ten MNIST test pictures that are stored with the model. */
static void show_stored_digit (void)
{
    strokes_clear(&s_strokes);
    for (int i = 0; i < (STROKES_IMAGE_SIZE * STROKES_IMAGE_SIZE); i++)
    {
        s_image[i] = (uint8_t) ((int) g_model_digits_test_input[s_stored_index][i] + 128);
    }

    s_showing_stored = true;
    s_dirty          = false;
    classify();
    report("Stored MNIST digit");
    s_stored_index = (s_stored_index + 1) % MODEL_DIGITS_TESTS;
}

static void selftest (void)
{
    s_selftest = nn_selftest(&g_model_digits, &g_model_digits_test_input[0][0], &g_model_digits_test_output[0][0],
                             MODEL_DIGITS_TESTS, s_arena);

    console_printf("Engine self-test on %d stored digits: scalar %s, Helium %s\n", MODEL_DIGITS_TESTS,
                   (0U == (s_selftest & NN_SELFTEST_SCALAR_WRONG)) ? "OK" : "WRONG",
                   (0U != (s_selftest & NN_SELFTEST_NO_HELIUM)) ? "not built" :
                   ((0U == (s_selftest & NN_SELFTEST_HELIUM_WRONG)) ? "OK" : "WRONG"));

    for (int impl = 0; impl < 2; impl++)
    {
        uint32_t t0 = board_micros();

        (void) nn_run(&g_model_digits, g_model_digits_test_input[0], s_arena, (nn_impl_t) impl, NULL);
        s_time_us[impl] = board_micros() - t0;
    }

    console_printf("One inference: scalar %u us, Helium %u us\n", (unsigned) s_time_us[0], (unsigned) s_time_us[1]);

    s_impl = (0U == (s_selftest & (NN_SELFTEST_HELIUM_WRONG | NN_SELFTEST_NO_HELIUM))) ? NN_IMPL_HELIUM :
             NN_IMPL_SCALAR;
}

static void toggle_helium (void)
{
    if (0U != (s_selftest & (NN_SELFTEST_HELIUM_WRONG | NN_SELFTEST_NO_HELIUM)))
    {
        console_puts("Helium kernels are not available (see the self-test result)\n");

        return;
    }

    s_impl  = (NN_IMPL_HELIUM == s_impl) ? NN_IMPL_SCALAR : NN_IMPL_HELIUM;
    s_dirty = s_have_result && !s_showing_stored;
    console_printf("Kernels: %s\n", (NN_IMPL_HELIUM == s_impl) ? "Helium" : "scalar");
}

/*******************************************************************************************************************
 * Screen
 ******************************************************************************************************************/

static void draw_canvas (appkit_frame_t * f)
{
    gfx_surface_t * s = &f->screen;

    gfx_fill_rect(s, CANVAS_X, CANVAS_Y, CANVAS_SIZE, CANVAS_SIZE, GFX_BLACK);
    gfx_rect(s, CANVAS_X - 1, CANVAS_Y - 1, CANVAS_SIZE + 2, CANVAS_SIZE + 2, GFX_PANEL_HI);

    if (s_showing_stored)
    {
        /* The stored picture itself, 16 times enlarged. */
        gfx_blit_gray_scaled(s, CANVAS_X, CANVAS_Y, s_image, STROKES_IMAGE_SIZE, STROKES_IMAGE_SIZE,
                             STROKES_IMAGE_SIZE, 16);
        gfx_text(s, CANVAS_X + 8, CANVAS_Y + 8, &gfx_font_small, GFX_TEXT_DIM, "stored MNIST test picture");

        return;
    }

    if (0 == s_strokes.count)
    {
        gfx_text_centered(s, CANVAS_X, CANVAS_Y + 196, CANVAS_SIZE, &gfx_font_large, GFX_PANEL_HI,
                          s_touch_ok ? "draw a digit" : "no touch panel");
        gfx_text_centered(s, CANVAS_X, CANVAS_Y + 240, CANVAS_SIZE, &gfx_font_small, GFX_PANEL_HI,
                          s_touch_ok ? "one digit, as large as you like" : "S2 shows stored MNIST digits");

        return;
    }

    /* The finger path as a thick line: discs placed every few pixels along each segment. */
    for (int i = 0; i < s_strokes.count; i++)
    {
        const stroke_point_t * a = &s_strokes.points[i];

        if (a->x < 0)
        {
            continue;
        }

        gfx_fill_circle(s, a->x, a->y, PEN_RADIUS, GFX_WHITE);

        if (((i + 1) < s_strokes.count) && (s_strokes.points[i + 1].x >= 0))
        {
            const stroke_point_t * b     = &s_strokes.points[i + 1];
            int                    dx    = b->x - a->x;
            int                    dy    = b->y - a->y;
            int                    adx   = (dx < 0) ? -dx : dx;
            int                    ady   = (dy < 0) ? -dy : dy;
            int                    steps = ((adx > ady) ? adx : ady) / 4;

            for (int k = 1; k < steps; k++)
            {
                gfx_fill_circle(s, a->x + ((dx * k) / steps), a->y + ((dy * k) / steps), PEN_RADIUS, GFX_WHITE);
            }
        }
    }
}

static void draw_result (appkit_frame_t * f, int y)
{
    gfx_surface_t * s = &f->screen;
    char            text[32];

    /* What the network sees, five times enlarged. */
    gfx_blit_gray_scaled(s, 16, y, s_image, STROKES_IMAGE_SIZE, STROKES_IMAGE_SIZE, STROKES_IMAGE_SIZE, 5);
    gfx_rect(s, 15, y - 1, 142, 142, GFX_PANEL_HI);
    gfx_text(s, 16, y + 146, &gfx_font_small, GFX_TEXT_DIM, "network input");

    if (!s_have_result)
    {
        gfx_text_scaled(s, 176, y + 4, &gfx_font_large, 4, GFX_PANEL_HI, "?");

        return;
    }

    /* The answer, large. Gray when the network is not sure. */
    bool sure = (s_prob[s_digit] > 0.6f);

    text[0] = (char) ('0' + s_digit);
    text[1] = '\0';
    gfx_text_scaled(s, 176, y + 4, &gfx_font_large, 4, sure ? GFX_GOOD : GFX_WARN, text);
    (void) fmt_snprintf(text, sizeof(text), "%u %%", (unsigned) ((s_prob[s_digit] * 100.0f) + 0.5f));
    gfx_text_centered(s, 160, y + 136, 96, &gfx_font_medium, sure ? GFX_GOOD : GFX_WARN, text);

    /* One bar per digit. */
    for (int d = 0; d < 10; d++)
    {
        int row = y + (d * 16);
        int pct = (int) ((s_prob[d] * 100.0f) + 0.5f);

        text[0] = (char) ('0' + d);
        text[1] = '\0';
        gfx_text(s, 268, row, &gfx_font_small, (d == s_digit) ? GFX_TEXT : GFX_TEXT_DIM, text);
        ui_bar(s, &UI_RECT(284, row + 3, 140, 10), pct, 100, (d == s_digit) ? GFX_GOOD : GFX_ACCENT);
        (void) fmt_snprintf(text, sizeof(text), "%d", pct);
        gfx_text_right(s, 464, row, &gfx_font_small, (d == s_digit) ? GFX_TEXT : GFX_TEXT_DIM, text);
    }
}

static void draw_info (appkit_frame_t * f, int y)
{
    gfx_surface_t * s      = &f->screen;
    bool            helium = (NN_IMPL_HELIUM == s_impl);
    char            text[64];
    int             ly = y + 10;

    ui_panel(s, &UI_RECT(8, y, 464, 112), NULL);

    (void) fmt_snprintf(text, sizeof(text), "%u us with %s kernels", (unsigned) s_time_us[s_impl],
                        helium ? "Helium" : "scalar");
    ly = ui_label_value(s, 24, ly, 432, "Inference", text, helium ? GFX_GOOD : GFX_WARN);
    (void) fmt_snprintf(text, sizeof(text), "%u us / %u us", (unsigned) s_time_us[0], (unsigned) s_time_us[1]);
    ly = ui_label_value(s, 24, ly, 432, "Scalar / Helium", text, GFX_TEXT);

    if (0U != (s_selftest & NN_SELFTEST_SCALAR_WRONG))
    {
        ly = ui_label_value(s, 24, ly, 432, "Self-test on 10 stored digits", "FAILED", GFX_BAD);
    }
    else if (0U != (s_selftest & (NN_SELFTEST_HELIUM_WRONG | NN_SELFTEST_NO_HELIUM)))
    {
        ly = ui_label_value(s, 24, ly, 432, "Self-test on 10 stored digits", "scalar only", GFX_WARN);
    }
    else
    {
        ly = ui_label_value(s, 24, ly, 432, "Self-test on 10 stored digits", "bit exact, both kernels", GFX_GOOD);
    }

    (void) fmt_snprintf(text, sizeof(text), "%u layers, %u bytes, %u multiply-adds",
                        (unsigned) g_model_digits.layer_count, (unsigned) g_model_digits.param_bytes,
                        (unsigned) g_model_digits.macs);
    ly = ui_label_value(s, 24, ly, 432, "Model", text, GFX_TEXT_DIM);
#if MODEL_DIGITS_INT8_ACCURACY_X100 > 0
    (void) fmt_snprintf(text, sizeof(text), "%u.%02u %% as 8 bit, %u.%02u %% as float",
                        (unsigned) (MODEL_DIGITS_INT8_ACCURACY_X100 / 100),
                        (unsigned) (MODEL_DIGITS_INT8_ACCURACY_X100 % 100),
                        (unsigned) (MODEL_DIGITS_FLOAT_ACCURACY_X100 / 100),
                        (unsigned) (MODEL_DIGITS_FLOAT_ACCURACY_X100 % 100));
#else
    (void) fmt_snprintf(text, sizeof(text), "%u.%02u %% before quantisation",
                        (unsigned) (MODEL_DIGITS_FLOAT_ACCURACY_X100 / 100),
                        (unsigned) (MODEL_DIGITS_FLOAT_ACCURACY_X100 % 100));
#endif
    (void) ui_label_value(s, 24, ly, 432, "MNIST test set", text, GFX_TEXT_DIM);
}

/*******************************************************************************************************************
 * Application entry points
 ******************************************************************************************************************/

void app_init (void)
{
    s_touch_ok = (0U != (appkit_start("touch digit recogniser", APPKIT_TOUCH) & APPKIT_TOUCH));

    clear_all();
    s_stored_index = 0;
    s_last_lift_ms = 0U;

    console_printf("Model: %s, %u bytes of parameters, %u multiply-adds\n", g_model_digits.name,
                   (unsigned) g_model_digits.param_bytes, (unsigned) g_model_digits.macs);
    selftest();
    console_puts("Keys: c clear, h Helium on/off, d next stored digit\n");

    if (!s_touch_ok)
    {
        show_stored_digit();
    }
}

void app_step (void)
{
    static appkit_frame_t frame;
    gfx_surface_t       * s = &frame.screen;

    appkit_begin(&frame);

    int key = console_getc();

    if (board_button_pressed(BOARD_BUTTON_S1) || ('c' == key))
    {
        clear_all();
    }

    if (board_button_pressed(BOARD_BUTTON_S2) || ('d' == key))
    {
        show_stored_digit();
    }

    if ('h' == key)
    {
        toggle_helium();
    }

    /* Finger on the canvas: collect the path. */
    bool on_canvas = frame.touch.down && (frame.touch.x >= CANVAS_X) && (frame.touch.x < (CANVAS_X + CANVAS_SIZE)) &&
                     (frame.touch.y >= CANVAS_Y) && (frame.touch.y < (CANVAS_Y + CANVAS_SIZE));

    if (on_canvas)
    {
        /* A touch after a pause starts a new digit, so there is no need to press CLEAR every time. */
        if (!s_strokes.pen_down && (s_showing_stored || ((s_strokes.count > 0) &&
                                                         ((frame.now_ms - s_last_lift_ms) > NEW_DIGIT_MS))))
        {
            clear_all();
        }

        int before = s_strokes.count;

        strokes_add(&s_strokes, frame.touch.x, frame.touch.y);
        s_dirty = s_dirty || (s_strokes.count != before);
    }
    else if (s_strokes.pen_down)
    {
        strokes_lift(&s_strokes);
        s_last_lift_ms = frame.now_ms;

        if (s_have_result || s_dirty)
        {
            if (s_dirty)
            {
                (void) strokes_render(&s_strokes, s_image);
                classify();
                s_dirty = false;
            }

            report("Recognised");
        }
    }
    else
    {
        /* no finger, nothing in progress */
    }

    /* Classify while the finger moves: the answer follows the drawing. */
    if (s_dirty && (strokes_points(&s_strokes) >= 2))
    {
        (void) strokes_render(&s_strokes, s_image);
        classify();
        s_dirty = false;
    }

    board_led(BOARD_LED_GREEN, s_have_result && (s_prob[s_digit] > 0.6f));
    board_led(BOARD_LED_BLUE, frame.touch.down);

    gfx_fill(s, GFX_BG);
    draw_canvas(&frame);
    draw_result(&frame, 508);
    draw_info(&frame, 680);

    if (ui_button(s, &frame.touch, &UI_RECT(8, 800, 228, 46), "CLEAR", false))
    {
        clear_all();
    }

    if (ui_button(s, &frame.touch, &UI_RECT(244, 800, 110, 46), "HELIUM", NN_IMPL_HELIUM == s_impl))
    {
        toggle_helium();
    }

    if (ui_button(s, &frame.touch, &UI_RECT(362, 800, 110, 46), "STORED", s_showing_stored))
    {
        show_stored_digit();
    }

    (void) appkit_header(&frame, "DIGIT RECOGNISER");
    appkit_end(&frame);
}
