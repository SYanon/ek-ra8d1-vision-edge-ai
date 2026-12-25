/*
 * 01_vision_lab - live image processing with scalar and Helium kernels
 *
 * The camera picture runs through one of eight processing modes and is shown
 * on the LCD together with the time every stage takes. Each kernel exists
 * twice: in plain C and hand written with Arm Helium (MVE) intrinsics. The
 * HELIUM button (or S1) switches between them while the picture runs, and
 * BENCHMARK times all kernels in both versions, once on the camera image in
 * SDRAM and once on a small block that stays inside the data cache.
 *
 *   S1  Helium on/off        S2  next mode
 *   console keys: m next mode, h Helium on/off, b benchmark, f freeze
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
#include "util/fmt.h"
#include "util/stats.h"
#include "vision/convert.h"
#include "vision/filters.h"

#define W    (VIS_PREVIEW_WIDTH)
#define H    (VIS_PREVIEW_HEIGHT)
#define N    ((uint32_t) (W * H))

typedef enum
{
    MODE_COLOR = 0,
    MODE_GRAY,
    MODE_EDGES,
    MODE_OUTLINE,
    MODE_THRESHOLD,
    MODE_MOTION,
    MODE_EQUALIZE,
    MODE_HEAT,
    MODE_COUNT
} mode_t;

static const char * const s_mode_names[MODE_COUNT] =
{
    "COLOR", "GRAY", "EDGES", "OUTLINE", "THRESH", "MOTION", "EQUAL", "HEAT"
};

/* What the kernel line of the measurement panel says in each mode. */
static const char * const s_kernel_names[MODE_COUNT] =
{
    "none (colour conversion only)", "none (gray conversion only)", "Sobel 3x3", "Sobel 3x3 + overlay",
    "Otsu level + threshold", "absdiff + count", "equalise (table lookup)", "none (false colour)"
};

/* The working images. They are large, so they live in the SDRAM. */
static uint16_t s_rgb[W * H] BOARD_SDRAM_NOINIT;
static uint8_t  s_gray[W * H] BOARD_SDRAM_NOINIT;
static uint8_t  s_prev[W * H] BOARD_SDRAM_NOINIT;
static uint8_t  s_out[W * H] BOARD_SDRAM_NOINIT;

static gfx_color_t s_pal_gray[256];
static gfx_color_t s_pal_heat[256];
static gfx_color_t s_pal_edges[256];
static gfx_color_t s_pal_motion[256];

static bool           s_camera_ok;
static bool           s_have_image;
static bool           s_mirror;
static bool           s_freeze;
static int            s_mode;
static uint32_t       s_selftest;
static uint32_t       s_hist[256];
static uint32_t       s_mean;
static uint32_t       s_level;
static uint32_t       s_motion_x10;    /* share of changed pixels in tenths of a percent */
static rate_meter_t   s_camera_rate;
static duration_avg_t s_time_convert;
static duration_avg_t s_time_kernel;
static duration_avg_t s_time_stats;

/*******************************************************************************************************************
 * Benchmark
 ******************************************************************************************************************/

#define BENCH_KERNELS    (5)
#define BENCH_REPEATS    (6)
#define SMALL_W          (64)
#define SMALL_H          (48)
#define SMALL_STEP       (7)                                /* every 7th pixel of the camera image        */
#define SMALL_N          ((uint32_t) (SMALL_W * SMALL_H))   /* 3 KB per image: two inputs and the output  */
                                                            /* together stay inside the data cache        */
#define SMALL_LOOPS      (100U)

typedef struct
{
    /* [0 = camera image in SDRAM, time in microseconds, 1 = small block, time in nanoseconds]
     * [0 = scalar, 1 = Helium] */
    uint32_t time[2][2];
} bench_row_t;

static const char * const s_bench_names[BENCH_KERNELS] = {"absdiff", "threshold", "sum", "count", "sobel 3x3"};
static bench_row_t        s_bench[BENCH_KERNELS];
static bool               s_bench_done;
static volatile uint32_t  s_sink;      /* keeps the compiler from dropping results that are not used */

static uint8_t s_small_a[SMALL_W * SMALL_H];
static uint8_t s_small_b[SMALL_W * SMALL_H];
static uint8_t s_small_out[SMALL_W * SMALL_H];

static void bench_call (int kernel, int helium, const uint8_t * a, const uint8_t * b, uint8_t * out, int w, int h)
{
    uint32_t n = (uint32_t) (w * h);

    switch (kernel)
    {
        case 0:
        {
            if (helium) { vis_absdiff_helium(a, b, out, n); } else { vis_absdiff_scalar(a, b, out, n); }

            break;
        }

        case 1:
        {
            if (helium) { vis_threshold_helium(a, out, n, 128U); } else { vis_threshold_scalar(a, out, n, 128U); }

            break;
        }

        case 2:
        {
            s_sink = helium ? vis_sum_helium(a, n) : vis_sum_scalar(a, n);
            break;
        }

        case 3:
        {
            s_sink = helium ? vis_count_above_helium(a, n, 128U) : vis_count_above_scalar(a, n, 128U);
            break;
        }

        default:
        {
            if (helium) { vis_sobel_helium(a, out, w, h); } else { vis_sobel_scalar(a, out, w, h); }

            break;
        }
    }
}

static void run_benchmark (void)
{
    /* The small block is a reduced copy of the camera image, so both tests see the same kind of data. */
    for (int y = 0; y < SMALL_H; y++)
    {
        for (int x = 0; x < SMALL_W; x++)
        {
            s_small_a[(y * SMALL_W) + x] = s_gray[((y * SMALL_STEP) * W) + (x * SMALL_STEP)];
            s_small_b[(y * SMALL_W) + x] = s_prev[((y * SMALL_STEP) * W) + (x * SMALL_STEP)];
        }
    }

    for (int kernel = 0; kernel < BENCH_KERNELS; kernel++)
    {
        for (int helium = 0; helium < 2; helium++)
        {
            uint32_t best_big   = UINT32_MAX;
            uint32_t best_small = UINT32_MAX;

            /* The fastest of several runs is the least disturbed by interrupts. */
            for (int repeat = 0; repeat < BENCH_REPEATS; repeat++)
            {
                uint32_t t0 = board_micros();

                bench_call(kernel, helium, s_gray, s_prev, s_out, W, H);

                uint32_t t1 = board_micros();

                for (uint32_t loop = 0U; loop < SMALL_LOOPS; loop++)
                {
                    bench_call(kernel, helium, s_small_a, s_small_b, s_small_out, SMALL_W, SMALL_H);
                }

                uint32_t t2 = board_micros();

                if ((t1 - t0) < best_big)
                {
                    best_big = t1 - t0;
                }

                if ((t2 - t1) < best_small)
                {
                    best_small = t2 - t1;
                }
            }

            /* One run on the small block takes only a few microseconds, so it is reported in nanoseconds:
             * the time of all loops in microseconds, times 1000, divided by the number of loops. */
            s_bench[kernel].time[0][helium] = best_big;
            s_bench[kernel].time[1][helium] = (best_small * 1000U) / SMALL_LOOPS;
        }
    }

    s_bench_done = true;
}

/* "x7.5" style gain, with a guard against a zero time. */
static void format_bench_row (char * text, size_t size, int kernel)
{
    const bench_row_t * row = &s_bench[kernel];
    uint32_t            gain[2];

    for (int i = 0; i < 2; i++)
    {
        uint32_t fast = (0U == row->time[i][1]) ? 1U : row->time[i][1];

        gain[i] = (uint32_t) (((uint64_t) row->time[i][0] * 10U) / fast);
    }

    (void) fmt_snprintf(text, size, "%-9s %6u %6u %3u.%ux  %6u %6u %3u.%ux", s_bench_names[kernel],
                        (unsigned) row->time[0][0], (unsigned) row->time[0][1], (unsigned) (gain[0] / 10U),
                        (unsigned) (gain[0] % 10U), (unsigned) row->time[1][0], (unsigned) row->time[1][1],
                        (unsigned) (gain[1] / 10U), (unsigned) (gain[1] % 10U));
}

static const char s_bench_head_1[] = "          image in SDRAM, us    64x48 in cache, ns";
static const char s_bench_head_2[] = "kernel    scalar helium  gain   scalar helium  gain";

static void print_benchmark (void)
{
    char text[72];

    console_printf("\nKernel benchmark (%s build)\n%s\n%s\n",
                   vis_helium_built() ? "Helium" : "scalar only", s_bench_head_1, s_bench_head_2);
    for (int kernel = 0; kernel < BENCH_KERNELS; kernel++)
    {
        format_bench_row(text, sizeof(text), kernel);
        console_printf("%s\n", text);
    }
}

/*******************************************************************************************************************
 * Processing of one camera frame
 ******************************************************************************************************************/

static void process_frame (const uint8_t * frame)
{
    uint32_t t0 = board_micros();

    vis_yuv_to_gray_preview(frame, s_gray, s_mirror);
    if ((MODE_COLOR == s_mode) || (MODE_OUTLINE == s_mode))
    {
        vis_yuv_to_rgb565_preview(frame, s_rgb, W, s_mirror);
    }

    uint32_t t1 = board_micros();

    vis_histogram(s_gray, N, s_hist);
    s_mean = vis_sum(s_gray, N) / N;

    uint32_t t2 = board_micros();

    switch (s_mode)
    {
        case MODE_EDGES:
        {
            vis_sobel(s_gray, s_out, W, H);
            break;
        }

        case MODE_OUTLINE:
        {
            /* Strong edges are painted green on top of the colour picture. */
            vis_sobel(s_gray, s_out, W, H);
            for (uint32_t i = 0U; i < N; i++)
            {
                if (s_out[i] > 96U)
                {
                    s_rgb[i] = GFX_GOOD;
                }
            }

            break;
        }

        case MODE_THRESHOLD:
        {
            s_level = vis_otsu_level(s_hist, N);
            vis_threshold(s_gray, s_out, N, (uint8_t) s_level);
            break;
        }

        case MODE_MOTION:
        {
            /* Pixels that differ from the previous frame by more than a noise margin count as motion. */
            vis_absdiff(s_gray, s_prev, s_out, N);
            s_motion_x10 = (uint32_t) (((uint64_t) vis_count_above(s_out, N, 24U) * 1000U) / N);
            break;
        }

        case MODE_EQUALIZE:
        {
            uint8_t lut[256];

            vis_equalize_lut(s_hist, N, lut);
            vis_apply_lut(s_gray, s_out, N, lut);
            break;
        }

        default:
        {
            break;
        }
    }

    uint32_t t3 = board_micros();

    if (MODE_MOTION == s_mode)
    {
        memcpy(s_prev, s_gray, N);     /* not timed: bookkeeping, not part of the kernel */
        board_led(BOARD_LED_RED, s_motion_x10 > 15U);
    }

    duration_add(&s_time_convert, t1 - t0);
    duration_add(&s_time_stats, t2 - t1);
    duration_add(&s_time_kernel, t3 - t2);
    s_have_image = true;
}

/*******************************************************************************************************************
 * Screen
 ******************************************************************************************************************/

static void set_mode (int mode)
{
    if (mode != s_mode)
    {
        s_mode = mode;
        memset(&s_time_kernel, 0, sizeof(s_time_kernel));
        memset(&s_time_convert, 0, sizeof(s_time_convert));
        board_led(BOARD_LED_RED, false);
        console_printf("Mode %s\n", s_mode_names[s_mode]);
    }
}

static void toggle_helium (void)
{
    vis_impl_t now = vis_set_impl((VIS_IMPL_HELIUM == vis_get_impl()) ? VIS_IMPL_SCALAR : VIS_IMPL_HELIUM);

    memset(&s_time_kernel, 0, sizeof(s_time_kernel));
    memset(&s_time_stats, 0, sizeof(s_time_stats));
    board_led(BOARD_LED_GREEN, VIS_IMPL_HELIUM == now);
    console_printf("Kernels: %s\n", (VIS_IMPL_HELIUM == now) ? "Helium" : "scalar");
}

static void draw_picture (gfx_surface_t * s)
{
    if (!s_have_image)
    {
        gfx_text_centered(s, 0, APPKIT_TOP + 170, 480, &gfx_font_medium, GFX_TEXT_DIM, "waiting for the camera");

        return;
    }

    switch (s_mode)
    {
        case MODE_COLOR:
        case MODE_OUTLINE:
        {
            gfx_blit_rgb565(s, 0, APPKIT_TOP, s_rgb, W, H, W);
            break;
        }

        case MODE_GRAY:
        {
            gfx_blit_palette(s, 0, APPKIT_TOP, s_gray, W, H, W, s_pal_gray);
            break;
        }

        case MODE_HEAT:
        {
            gfx_blit_palette(s, 0, APPKIT_TOP, s_gray, W, H, W, s_pal_heat);
            break;
        }

        case MODE_EDGES:
        {
            gfx_blit_palette(s, 0, APPKIT_TOP, s_out, W, H, W, s_pal_edges);
            break;
        }

        case MODE_MOTION:
        {
            gfx_blit_palette(s, 0, APPKIT_TOP, s_out, W, H, W, s_pal_motion);
            break;
        }

        default:
        {
            gfx_blit_palette(s, 0, APPKIT_TOP, s_out, W, H, W, s_pal_gray);
            break;
        }
    }
}

static void draw_measurements (appkit_frame_t * f, int y)
{
    gfx_surface_t * s      = &f->screen;
    bool            helium = (VIS_IMPL_HELIUM == vis_get_impl());
    char            text[72];
    uint32_t        top = 1U;

    ui_panel(s, &UI_RECT(8, y, 464, 160), "BRIGHTNESS HISTOGRAM");

    /* 256 columns, one per gray level. Square root scaling keeps small bins visible. */
    for (int i = 0; i < 256; i++)
    {
        if (s_hist[i] > top)
        {
            top = s_hist[i];
        }
    }

    gfx_fill_rect(s, 20, y + 28, 258, 98, GFX_BG);
    for (int i = 0; i < 256; i++)
    {
        int bar = (int) ((s_hist[i] * 96U) / top);

        gfx_fill_rect(s, 21 + i, y + 29 + (96 - bar), 1, bar, (MODE_THRESHOLD == s_mode) && ((uint32_t) i > s_level) ?
                      GFX_ACCENT : GFX_TEXT_DIM);
    }

    (void) fmt_snprintf(text, sizeof(text), "%s, %s", s_kernel_names[s_mode], helium ? "Helium" : "scalar C");
    gfx_text(s, 20, y + 134, &gfx_font_small, helium ? GFX_GOOD : GFX_WARN, text);

    int x  = 292;
    int ly = y + 28;

    (void) fmt_snprintf(text, sizeof(text), "%u.%u fps", (unsigned) (s_camera_rate.per_second_x10 / 10U),
                        (unsigned) (s_camera_rate.per_second_x10 % 10U));
    ly = ui_label_value(s, x, ly, 168, "Camera", text, GFX_TEXT);
    (void) fmt_snprintf(text, sizeof(text), "%u us", (unsigned) s_time_convert.average_us);
    ly = ui_label_value(s, x, ly, 168, "Convert", text, GFX_TEXT);
    (void) fmt_snprintf(text, sizeof(text), "%u us", (unsigned) s_time_stats.average_us);
    ly = ui_label_value(s, x, ly, 168, "Statistics", text, GFX_TEXT);
    (void) fmt_snprintf(text, sizeof(text), "%u us", (unsigned) s_time_kernel.average_us);
    ly = ui_label_value(s, x, ly, 168, "Kernel", text, helium ? GFX_GOOD : GFX_WARN);

    if (MODE_MOTION == s_mode)
    {
        (void) fmt_snprintf(text, sizeof(text), "%u.%u %%", (unsigned) (s_motion_x10 / 10U),
                            (unsigned) (s_motion_x10 % 10U));
        (void) ui_label_value(s, x, ly, 168, "Motion", text, (s_motion_x10 > 15U) ? GFX_BAD : GFX_TEXT);
    }
    else if (MODE_THRESHOLD == s_mode)
    {
        (void) fmt_snprintf(text, sizeof(text), "%u", (unsigned) s_level);
        (void) ui_label_value(s, x, ly, 168, "Otsu level", text, GFX_ACCENT);
    }
    else
    {
        (void) fmt_snprintf(text, sizeof(text), "%u", (unsigned) s_mean);
        (void) ui_label_value(s, x, ly, 168, "Mean level", text, GFX_TEXT);
    }
}

static void draw_benchmark (appkit_frame_t * f, int y)
{
    gfx_surface_t * s = &f->screen;
    char            text[72];

    ui_panel(s, &UI_RECT(8, y, 464, 136), NULL);

    if (0U != s_selftest)
    {
        (void) fmt_snprintf(text, sizeof(text), "Helium self-test FAILED (0x%X). Scalar code is used.",
                            (unsigned) s_selftest);
        gfx_text(s, 20, y + 10, &gfx_font_small, GFX_BAD, text);

        return;
    }

    if (!s_bench_done)
    {
        gfx_text(s, 20, y + 10, &gfx_font_small, GFX_GOOD, "Helium self-test passed: both versions agree exactly.");
        gfx_text(s, 20, y + 34, &gfx_font_small, GFX_TEXT_DIM, "BENCHMARK times every kernel in both versions, on the");
        gfx_text(s, 20, y + 52, &gfx_font_small, GFX_TEXT_DIM, "camera image (SDRAM) and on a block that fits the cache.");
        gfx_text(s, 20, y + 76, &gfx_font_small, GFX_TEXT_DIM, "S1 = Helium on/off    S2 = next mode");

        return;
    }

    gfx_text(s, 20, y + 8, &gfx_font_small, GFX_TEXT_DIM, s_bench_head_1);
    gfx_text(s, 20, y + 26, &gfx_font_small, GFX_TEXT_DIM, s_bench_head_2);
    for (int kernel = 0; kernel < BENCH_KERNELS; kernel++)
    {
        format_bench_row(text, sizeof(text), kernel);
        gfx_text(s, 20, y + 46 + (kernel * 17), &gfx_font_small, GFX_TEXT, text);
    }
}

/*******************************************************************************************************************
 * Application entry points
 ******************************************************************************************************************/

void app_init (void)
{
    gfx_color_t heat[256];

    s_camera_ok = (0U != (appkit_start("vision lab", APPKIT_TOUCH | APPKIT_CAMERA) & APPKIT_CAMERA));

    memset(s_rgb, 0, sizeof(s_rgb));
    memset(s_gray, 0, sizeof(s_gray));
    memset(s_prev, 0, sizeof(s_prev));
    memset(s_out, 0, sizeof(s_out));
    memset(s_hist, 0, sizeof(s_hist));
    s_have_image = false;
    s_bench_done = false;
    s_freeze     = false;
    s_mode       = MODE_COLOR;

    gfx_make_palette(s_pal_gray, 0);
    gfx_make_palette(s_pal_heat, 1);
    gfx_make_palette(s_pal_edges, 2);
    gfx_make_palette(heat, 1);
    for (int i = 0; i < 256; i++)
    {
        /* Frame differences are small numbers: stretch them by four for the display. */
        s_pal_motion[i] = heat[(i > 63) ? 255 : (i * 4)];
    }

    /* Both versions of every kernel must agree on this chip before the Helium versions may be used. */
    s_selftest = vis_selftest();
    if (0U == s_selftest)
    {
        (void) vis_set_impl(VIS_IMPL_HELIUM);
        console_puts("Helium self-test: PASS, vector kernels enabled\n");
    }
    else
    {
        console_printf("Helium self-test: FAIL (mask 0x%X), scalar kernels stay in use\n", (unsigned) s_selftest);
    }

    board_led(BOARD_LED_GREEN, VIS_IMPL_HELIUM == vis_get_impl());
    console_puts("Keys: m next mode, h Helium on/off, b benchmark, f freeze\n");
}

void app_step (void)
{
    static appkit_frame_t frame;
    gfx_surface_t       * s = &frame.screen;
    bool                  want_bench = false;

    appkit_begin(&frame);

    int key = console_getc();

    if (board_button_pressed(BOARD_BUTTON_S1) || ('h' == key))
    {
        toggle_helium();
    }

    if (board_button_pressed(BOARD_BUTTON_S2) || ('m' == key))
    {
        set_mode((s_mode + 1) % MODE_COUNT);
    }

    if ('f' == key)
    {
        s_freeze = !s_freeze;
    }

    if ('b' == key)
    {
        want_bench = true;
    }

    if (s_camera_ok && !s_freeze)
    {
        const uint8_t * image = camera_acquire(0U);

        if (0 != image)
        {
            process_frame(image);
            camera_release();
            rate_meter_event(&s_camera_rate, frame.now_ms);
        }
    }

    (void) rate_meter_update(&s_camera_rate, frame.now_ms);

    gfx_fill(s, GFX_BG);

    if (!s_camera_ok)
    {
        appkit_camera_missing(&frame, 120);
    }
    else
    {
        draw_picture(s);
    }

    /* Two rows of mode buttons. */
    for (int i = 0; i < MODE_COUNT; i++)
    {
        if (ui_button(s, &frame.touch, &UI_RECT(8 + ((i % 4) * 118), 408 + ((i / 4) * 46), 110, 40), s_mode_names[i],
                      i == s_mode))
        {
            set_mode(i);
        }
    }

    if (ui_button(s, &frame.touch, &UI_RECT(8, 500, 110, 40), "HELIUM", VIS_IMPL_HELIUM == vis_get_impl()))
    {
        toggle_helium();
    }

    if (ui_button(s, &frame.touch, &UI_RECT(126, 500, 110, 40), "MIRROR", s_mirror))
    {
        s_mirror = !s_mirror;
    }

    if (ui_button(s, &frame.touch, &UI_RECT(244, 500, 110, 40), "FREEZE", s_freeze))
    {
        s_freeze = !s_freeze;
    }

    if (ui_button(s, &frame.touch, &UI_RECT(362, 500, 110, 40), "BENCHMARK", false))
    {
        want_bench = true;
    }

    if (want_bench && s_have_image)
    {
        run_benchmark();
        print_benchmark();
    }

    draw_measurements(&frame, 548);
    draw_benchmark(&frame, 714);
    (void) appkit_header(&frame, "VISION LAB");

    appkit_end(&frame);
}
