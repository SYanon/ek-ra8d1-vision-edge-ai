/*
 * 02_person_detect - is there a person in front of the camera?
 *
 * A MobileNet v1 (width 0.25, 96 x 96 gray input, 8 bit quantised, about
 * 7 million multiply-accumulate operations) runs on every camera frame on
 * the inference engine in common/nn. The network is the "person detection"
 * example model of TensorFlow Lite Micro. The engine here is written from
 * scratch. On a PC it was compared with TensorFlow Lite Micro (double
 * rounding build) and agrees in every value of every layer.
 *
 * At start-up the firmware proves that on the real chip: three stored inputs
 * run through the scalar and the Helium kernels and the results are compared
 * with reference values. Only then is the Helium path enabled.
 *
 *   S1  Helium on/off        S2  picture source (camera, test picture 1, test picture 2)
 *   console keys: h Helium on/off, s source, m mirror, p layer profile
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "appkit/appkit.h"
#include "board/app.h"
#include "board/board.h"
#include "board/camera.h"
#include "board/console.h"
#include "board/lcd.h"
#include "model_person.h"
#include "nn/nn.h"
#include "util/fmt.h"
#include "util/stats.h"
#include "vision/convert.h"

#define IN_SIZE          (96)                      /* the network sees 96 x 96 pixels          */
#define CROP_X           (80)                      /* centre 480 x 480 of the 640 x 480 frame  */
#define CROP_BLOCK       (5)                       /* 480 / 96: average 5 x 5 pixels into one  */
#define PERSON_INDEX     (1)                       /* output 0 = no person, output 1 = person  */

/* Decision with hysteresis on the smoothed probability, in percent. */
#define PERSON_ON        (60)
#define PERSON_OFF       (40)

typedef enum
{
    SOURCE_CAMERA = 0,
    SOURCE_TEST_1,
    SOURCE_TEST_2,
    SOURCE_COUNT
} source_t;

/* The model file holds three stored inputs (see ml/README.md). Number 0 shows a person and number 2 a
 * giraffe. Number 1 is the giraffe the way the TensorFlow Lite Micro example feeds it, which is not a
 * natural picture, so it is used by the self-test only. */
static const int s_test_picture[2] = {0, 2};

static uint16_t s_preview[VIS_PREVIEW_WIDTH * VIS_PREVIEW_HEIGHT] BOARD_SDRAM_NOINIT;
static uint8_t  s_input_gray[IN_SIZE * IN_SIZE];   /* what the network sees, as a picture   */
static int8_t   s_input[IN_SIZE * IN_SIZE];        /* the same as network input             */
static int8_t   s_arena[MODEL_PERSON_ARENA_BYTES];
static uint32_t s_layer_us[MODEL_PERSON_LAYERS];

static bool           s_camera_ok;
static bool           s_have_preview;
static bool           s_have_result;
static bool           s_mirror;
static bool           s_person;
static int            s_source;
static uint32_t       s_selftest;
static nn_impl_t      s_impl;
static uint32_t       s_percent_x10;               /* probability of "person" from the last inference */
static uint32_t       s_smooth_x10;                /* smoothed over the last few inferences           */
static int8_t         s_logits[2];
static uint32_t       s_time_us[2];                /* latest inference time, scalar and Helium        */
static rate_meter_t   s_rate;
static duration_avg_t s_time_avg;
static uint32_t       s_last_test_ms;

/*******************************************************************************************************************
 * Inference
 ******************************************************************************************************************/

static void run_network (void)
{
    nn_profile_t profile = {.clock_us = board_micros, .layer_us = s_layer_us};
    float        p[2];
    uint32_t     t0 = board_micros();

    const int8_t * out = nn_run(&g_model_person, s_input, s_arena, s_impl, &profile);

    uint32_t us = board_micros() - t0;

    s_time_us[s_impl] = us;
    duration_add(&s_time_avg, us);

    s_logits[0] = out[0];
    s_logits[1] = out[1];
    nn_softmax(&g_model_person, out, p);
    s_percent_x10 = (uint32_t) ((p[PERSON_INDEX] * 1000.0f) + 0.5f);

    /* A single frame can flicker. Follow the result with one third of the difference per inference. */
    s_smooth_x10 = s_have_result ? (((s_smooth_x10 * 2U) + s_percent_x10 + 1U) / 3U) : s_percent_x10;

    bool person = s_person ? (s_smooth_x10 > (PERSON_OFF * 10U)) : (s_smooth_x10 > (PERSON_ON * 10U));

    if ((person != s_person) || !s_have_result)
    {
        console_printf("%s  (%u.%u %%, outputs %d / %d, %u us)\n", person ? "PERSON" : "no person",
                       (unsigned) (s_smooth_x10 / 10U), (unsigned) (s_smooth_x10 % 10U), (int) s_logits[0],
                       (int) s_logits[1], (unsigned) us);
    }

    s_person      = person;
    s_have_result = true;
    board_led(BOARD_LED_GREEN, s_person);
}

/* Camera frame to network input: the centre square, each 5 x 5 block averaged to one pixel. */
static void input_from_camera (const uint8_t * frame)
{
    vis_yuv_to_gray_blocks(frame, CROP_X, 0, CROP_BLOCK, s_input_gray, IN_SIZE, IN_SIZE);

    if (s_mirror)
    {
        for (int y = 0; y < IN_SIZE; y++)
        {
            uint8_t * row = &s_input_gray[y * IN_SIZE];

            for (int x = 0; x < (IN_SIZE / 2); x++)
            {
                uint8_t t = row[x];

                row[x]               = row[IN_SIZE - 1 - x];
                row[IN_SIZE - 1 - x] = t;
            }
        }
    }

    /* The network was trained on pixel values scaled to -1 .. +1, which in its int8 format is pixel - 128. */
    for (int i = 0; i < (IN_SIZE * IN_SIZE); i++)
    {
        s_input[i] = (int8_t) ((int) s_input_gray[i] - 128);
    }
}

static void input_from_test_picture (int index)
{
    memcpy(s_input, g_model_person_test_input[index], sizeof(s_input));

    for (int i = 0; i < (IN_SIZE * IN_SIZE); i++)
    {
        s_input_gray[i] = (uint8_t) ((int) s_input[i] + 128);
    }
}

/* Start-up check on the real hardware: stored pictures in, stored results expected, both kernel versions. */
static void selftest (void)
{
    uint32_t us[2] = {0U, 0U};

    s_selftest = nn_selftest(&g_model_person, &g_model_person_test_input[0][0], &g_model_person_test_output[0][0],
                             MODEL_PERSON_TESTS, s_arena);

    console_printf("Engine self-test: scalar %s, Helium %s\n",
                   (0U == (s_selftest & NN_SELFTEST_SCALAR_WRONG)) ? "OK" : "WRONG",
                   (0U != (s_selftest & NN_SELFTEST_NO_HELIUM)) ? "not built" :
                   ((0U == (s_selftest & NN_SELFTEST_HELIUM_WRONG)) ? "OK" : "WRONG"));

    for (int impl = 0; impl < 2; impl++)
    {
        uint32_t t0 = board_micros();

        (void) nn_run(&g_model_person, g_model_person_test_input[0], s_arena, (nn_impl_t) impl, NULL);
        us[impl] = board_micros() - t0;
    }

    s_time_us[0] = us[0];
    s_time_us[1] = us[1];
    console_printf("One inference: scalar %u us, Helium %u us\n", (unsigned) us[0], (unsigned) us[1]);

    /* Helium is used only if it is built in and gave exactly the reference results. */
    s_impl = (0U == (s_selftest & (NN_SELFTEST_HELIUM_WRONG | NN_SELFTEST_NO_HELIUM))) ? NN_IMPL_HELIUM :
             NN_IMPL_SCALAR;
}

static void print_profile (void)
{
    const nn_model_t * m     = &g_model_person;
    uint32_t           total = 0U;

    console_printf("\nLayer profile, %s kernels\n #  type       output       us\n",
                   (NN_IMPL_HELIUM == s_impl) ? "Helium" : "scalar");
    for (int i = 0; i < m->layer_count; i++)
    {
        const nn_layer_t * l = &m->layers[i];

        console_printf("%2d  %-9s  %2ux%2ux%-3u  %6u\n", i, nn_op_name(l->op), (unsigned) l->out_h,
                       (unsigned) l->out_w, (unsigned) l->out_c, (unsigned) s_layer_us[i]);
        total += s_layer_us[i];
    }

    console_printf("total %u us\n", (unsigned) total);
}

/*******************************************************************************************************************
 * Screen
 ******************************************************************************************************************/

static void toggle_helium (void)
{
    if (0U != (s_selftest & (NN_SELFTEST_HELIUM_WRONG | NN_SELFTEST_NO_HELIUM)))
    {
        console_puts("Helium kernels are not available (see the self-test result)\n");

        return;
    }

    s_impl = (NN_IMPL_HELIUM == s_impl) ? NN_IMPL_SCALAR : NN_IMPL_HELIUM;
    memset(&s_time_avg, 0, sizeof(s_time_avg));
    console_printf("Kernels: %s\n", (NN_IMPL_HELIUM == s_impl) ? "Helium" : "scalar");
}

static void next_source (void)
{
    static const char * const names[SOURCE_COUNT] = {"camera", "test picture 1", "test picture 2"};

    s_source = (s_source + 1) % SOURCE_COUNT;
    if ((SOURCE_CAMERA == s_source) && !s_camera_ok)
    {
        s_source = SOURCE_TEST_1;
    }

    s_have_result  = false;
    s_last_test_ms = 0U;
    console_printf("Source: %s\n", names[s_source]);
}

static void draw_picture (appkit_frame_t * f)
{
    gfx_surface_t * s = &f->screen;

    if (SOURCE_CAMERA != s_source)
    {
        /* A stored test picture, three times enlarged. */
        gfx_blit_gray_scaled(s, 96, APPKIT_TOP + 36, s_input_gray, IN_SIZE, IN_SIZE, IN_SIZE, 3);
        gfx_text_centered(s, 0, APPKIT_TOP + 8, 480, &gfx_font_small, GFX_TEXT_DIM,
                          (SOURCE_TEST_1 == s_source) ? "stored test picture 1 of 2" : "stored test picture 2 of 2");
        gfx_text_centered(s, 0, APPKIT_TOP + 332, 480, &gfx_font_small, GFX_TEXT_DIM,
                          s_camera_ok ? "SOURCE or S2 switches back to the camera" :
                          "no camera found: showing the stored pictures");

        return;
    }

    if (!s_have_preview)
    {
        gfx_text_centered(s, 0, APPKIT_TOP + 170, 480, &gfx_font_medium, GFX_TEXT_DIM, "waiting for the camera");

        return;
    }

    gfx_blit_rgb565(s, 0, APPKIT_TOP, s_preview, VIS_PREVIEW_WIDTH, VIS_PREVIEW_HEIGHT, VIS_PREVIEW_WIDTH);

    /* The square the network looks at. The preview is 3/4 of the camera size, so 480 becomes 360. */
    gfx_color_t frame_color = s_person ? GFX_GOOD : GFX_TEXT_DIM;

    gfx_rect(s, 60, APPKIT_TOP, 360, 360, frame_color);
    gfx_rect(s, 61, APPKIT_TOP + 1, 358, 358, frame_color);
}

static void draw_result (appkit_frame_t * f, int y)
{
    gfx_surface_t * s = &f->screen;
    char            text[48];

    ui_panel(s, &UI_RECT(8, y, 464, 66), NULL);

    if (!s_have_result)
    {
        gfx_text(s, 24, y + 20, &gfx_font_medium, GFX_TEXT_DIM, "no result yet");

        return;
    }

    gfx_text(s, 24, y + 8, &gfx_font_large, s_person ? GFX_GOOD : GFX_TEXT_DIM, s_person ? "PERSON" : "NO PERSON");
    (void) fmt_snprintf(text, sizeof(text), "%u.%u %%", (unsigned) (s_smooth_x10 / 10U),
                        (unsigned) (s_smooth_x10 % 10U));
    gfx_text_right(s, 456, y + 8, &gfx_font_large, s_person ? GFX_GOOD : GFX_TEXT, text);
    ui_bar(s, &UI_RECT(24, y + 46, 432, 10), (int) s_smooth_x10, 1000, s_person ? GFX_GOOD : GFX_ACCENT);
}

static void draw_numbers (appkit_frame_t * f, int y)
{
    gfx_surface_t * s      = &f->screen;
    bool            helium = (NN_IMPL_HELIUM == s_impl);
    char            text[48];
    int             x  = 224;
    int             ly = y + 6;

    /* What the network sees, enlarged twice. */
    gfx_blit_gray_scaled(s, 16, y, s_input_gray, IN_SIZE, IN_SIZE, IN_SIZE, 2);
    gfx_rect(s, 15, y - 1, 194, 194, GFX_PANEL_HI);
    gfx_text(s, 16, y + 196, &gfx_font_small, GFX_TEXT_DIM, "network input 96 x 96");

    (void) fmt_snprintf(text, sizeof(text), "%u.%u %%", (unsigned) (s_percent_x10 / 10U),
                        (unsigned) (s_percent_x10 % 10U));
    ly = ui_label_value(s, x, ly, 240, "This frame", text, GFX_TEXT);
    (void) fmt_snprintf(text, sizeof(text), "%d / %d", (int) s_logits[0], (int) s_logits[1]);
    ly = ui_label_value(s, x, ly, 240, "Outputs no / yes", text, GFX_TEXT);
    (void) fmt_snprintf(text, sizeof(text), "%u.%u ms", (unsigned) (s_time_avg.average_us / 1000U),
                        (unsigned) ((s_time_avg.average_us % 1000U) / 100U));
    ly = ui_label_value(s, x, ly, 240, "Inference", text, helium ? GFX_GOOD : GFX_WARN);
    (void) fmt_snprintf(text, sizeof(text), "%u.%u per second", (unsigned) (s_rate.per_second_x10 / 10U),
                        (unsigned) (s_rate.per_second_x10 % 10U));
    ly = ui_label_value(s, x, ly, 240, "Rate", text, GFX_TEXT);

    if (0U != (s_selftest & NN_SELFTEST_SCALAR_WRONG))
    {
        ly = ui_label_value(s, x, ly, 240, "Self-test", "FAILED", GFX_BAD);
    }
    else if (0U != (s_selftest & (NN_SELFTEST_HELIUM_WRONG | NN_SELFTEST_NO_HELIUM)))
    {
        ly = ui_label_value(s, x, ly, 240, "Self-test", "scalar only", GFX_WARN);
    }
    else
    {
        ly = ui_label_value(s, x, ly, 240, "Self-test", "bit exact", GFX_GOOD);
    }

    ly = ui_label_value(s, x, ly, 240, "Kernels", helium ? "Helium" : "scalar C", helium ? GFX_GOOD : GFX_WARN);

    (void) fmt_snprintf(text, sizeof(text), "%u.%u / %u.%u ms", (unsigned) (s_time_us[0] / 1000U),
                        (unsigned) ((s_time_us[0] % 1000U) / 100U), (unsigned) (s_time_us[1] / 1000U),
                        (unsigned) ((s_time_us[1] % 1000U) / 100U));
    ly = ui_label_value(s, x, ly, 240, "Scalar / Helium", text, GFX_TEXT);

    if (s_time_us[1] > 0U)
    {
        uint32_t gain = (s_time_us[0] * 10U) / s_time_us[1];

        (void) fmt_snprintf(text, sizeof(text), "%u.%ux", (unsigned) (gain / 10U), (unsigned) (gain % 10U));
        ly = ui_label_value(s, x, ly, 240, "Helium speed-up", text, GFX_GOOD);
    }

    (void) fmt_snprintf(text, sizeof(text), "%u layers, %u KB", (unsigned) g_model_person.layer_count,
                        (unsigned) (g_model_person.param_bytes / 1024U));
    ly = ui_label_value(s, x, ly, 240, "Model", text, GFX_TEXT_DIM);
    (void) fmt_snprintf(text, sizeof(text), "%u.%u million", (unsigned) (g_model_person.macs / 1000000U),
                        (unsigned) ((g_model_person.macs % 1000000U) / 10000U));
    (void) ui_label_value(s, x, ly, 240, "Multiply-adds", text, GFX_TEXT_DIM);
}

/* One bar per layer: where the time of the last inference went. */
static void draw_layer_chart (appkit_frame_t * f, int y)
{
    static const gfx_color_t colors[] = {GFX_ACCENT, GFX_GOOD, GFX_CYAN, GFX_TEXT_DIM, GFX_TEXT_DIM, GFX_MAGENTA};
    gfx_surface_t          * s   = &f->screen;
    uint32_t                 top = 1U;

    ui_panel(s, &UI_RECT(8, y, 464, 92), "TIME PER LAYER");
    gfx_text_right(s, 460, y + 6, &gfx_font_small, GFX_ACCENT, "conv");
    gfx_text_right(s, 420, y + 6, &gfx_font_small, GFX_CYAN, "depthwise");
    gfx_text_right(s, 340, y + 6, &gfx_font_small, GFX_GOOD, "1x1");

    for (int i = 0; i < MODEL_PERSON_LAYERS; i++)
    {
        if (s_layer_us[i] > top)
        {
            top = s_layer_us[i];
        }
    }

    for (int i = 0; i < MODEL_PERSON_LAYERS; i++)
    {
        int bar = (int) ((s_layer_us[i] * 56U) / top);

        gfx_fill_rect(s, 20 + (i * 15), y + 28 + (56 - bar), 12, bar + 1, colors[g_model_person.layers[i].op]);
    }
}

/*******************************************************************************************************************
 * Application entry points
 ******************************************************************************************************************/

void app_init (void)
{
    s_camera_ok = (0U != (appkit_start("person detector", APPKIT_TOUCH | APPKIT_CAMERA) & APPKIT_CAMERA));

    memset(s_preview, 0, sizeof(s_preview));
    memset(s_input_gray, 0, sizeof(s_input_gray));
    memset(s_layer_us, 0, sizeof(s_layer_us));
    memset(&s_time_avg, 0, sizeof(s_time_avg));
    s_have_preview = false;
    s_have_result  = false;
    s_person       = false;
    s_source       = s_camera_ok ? SOURCE_CAMERA : SOURCE_TEST_1;
    s_last_test_ms = 0U;

    console_printf("Model: %s, %u layers, %u bytes of parameters, %u multiply-adds\n", g_model_person.name,
                   (unsigned) g_model_person.layer_count, (unsigned) g_model_person.param_bytes,
                   (unsigned) g_model_person.macs);
    selftest();
    console_puts("Keys: h Helium on/off, s source, m mirror, p layer profile\n");
}

void app_step (void)
{
    static appkit_frame_t frame;
    gfx_surface_t       * s = &frame.screen;

    appkit_begin(&frame);

    int key = console_getc();

    if (board_button_pressed(BOARD_BUTTON_S1) || ('h' == key))
    {
        toggle_helium();
    }

    if (board_button_pressed(BOARD_BUTTON_S2) || ('s' == key))
    {
        next_source();
    }

    if ('m' == key)
    {
        s_mirror = !s_mirror;
    }

    if ('p' == key)
    {
        print_profile();
    }

    if (SOURCE_CAMERA == s_source)
    {
        const uint8_t * image = camera_acquire(0U);

        if (0 != image)
        {
            vis_yuv_to_rgb565_preview(image, s_preview, VIS_PREVIEW_WIDTH, s_mirror);
            input_from_camera(image);
            camera_release();
            s_have_preview = true;
            run_network();
            rate_meter_event(&s_rate, frame.now_ms);
        }
    }
    else if ((0U == s_last_test_ms) || ((frame.now_ms - s_last_test_ms) >= 250U))
    {
        /* Stored pictures: four inferences per second are enough to watch the timing. */
        s_last_test_ms = frame.now_ms | 1U;
        input_from_test_picture(s_test_picture[s_source - SOURCE_TEST_1]);
        run_network();
        rate_meter_event(&s_rate, frame.now_ms);
    }
    else
    {
        /* nothing new in this frame */
    }

    (void) rate_meter_update(&s_rate, frame.now_ms);

    gfx_fill(s, GFX_BG);
    draw_picture(&frame);
    draw_result(&frame, 406);
    draw_numbers(&frame, 482);
    draw_layer_chart(&frame, 700);

    if (ui_button(s, &frame.touch, &UI_RECT(8, 800, 110, 46), "HELIUM", NN_IMPL_HELIUM == s_impl))
    {
        toggle_helium();
    }

    if (ui_button(s, &frame.touch, &UI_RECT(126, 800, 110, 46), "SOURCE", SOURCE_CAMERA != s_source))
    {
        next_source();
    }

    if (ui_button(s, &frame.touch, &UI_RECT(244, 800, 110, 46), "MIRROR", s_mirror))
    {
        s_mirror = !s_mirror;
    }

    if (ui_button(s, &frame.touch, &UI_RECT(362, 800, 110, 46), "PROFILE", false))
    {
        print_profile();
    }

    (void) appkit_header(&frame, "PERSON DETECTOR");
    appkit_end(&frame);
}
