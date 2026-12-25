/*
 * 00_bringup - board bring-up and diagnostics for the EK-RA8D1
 *
 * The first program to run on a new kit. It checks every part the other
 * projects rely on and reports on the LCD and on the serial console:
 *
 *   STATUS   start-up checks: clock, SDRAM, display, touch, camera, I2C scan
 *   LCD      colour bars, geometry pattern, solid colours (dead pixel check)
 *   TOUCH    up to five fingers with coordinates and a trail
 *   MEMORY   SDRAM address line and pattern test, speed with data cache on/off
 *   CAMERA   live picture, sensor test pattern compared with expected colours
 *
 * Without a working touch panel the button S2 steps through the pages, and
 * the keys 1 to 5 on the serial console select a page directly.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "appkit/appkit.h"
#include "board/app.h"
#include "board/board.h"
#include "board/camera.h"
#include "board/console.h"
#include "board/i2c_bus.h"
#include "board/lcd.h"
#include "board/touch.h"
#include "util/fmt.h"
#include "util/memtest.h"
#include "util/stats.h"
#include "vision/convert.h"

/*******************************************************************************************************************
 * Start-up checks
 ******************************************************************************************************************/

typedef enum
{
    ITEM_INFO = 0,
    ITEM_PASS,
    ITEM_FAIL
} item_state_t;

typedef struct
{
    const char * name;
    item_state_t state;
    char         detail[58];
} item_t;

#define ITEM_MAX    (10)

static item_t s_items[ITEM_MAX];
static int    s_item_count;
static bool   s_lcd_ok;
static bool   s_touch_ok;
static bool   s_camera_ok;

static void item_add(const char * name, item_state_t state, const char * format, ...) FMT_PRINTF_LIKE(3, 4);

static void item_add (const char * name, item_state_t state, const char * format, ...)
{
    static const char * const tags[] = {"INFO", "PASS", "FAIL"};

    if (s_item_count < ITEM_MAX)
    {
        item_t * item = &s_items[s_item_count++];
        va_list  args;

        item->name  = name;
        item->state = state;
        va_start(args, format);
        (void) fmt_vsnprintf(item->detail, sizeof(item->detail), format, args);
        va_end(args);

        console_printf("[%s] %-10s %s\n", tags[state], name, item->detail);
    }
}

static void run_checks (void)
{
    s_item_count = 0;
    console_puts("\n==== EK-RA8D1 bring-up and diagnostics ====\n");

    item_add("Console", ITEM_INFO, "SCI9 on the J-Link USB port, 115200 8N1");
    item_add("Firmware", ITEM_INFO, "FSP %s, built %s", board_fsp_version(), __DATE__);

    uint32_t hz = board_cpu_hz();
    item_add("CPU clock", (480000000U == hz) ? ITEM_PASS : ITEM_FAIL, "%u MHz, data cache %s",
             (unsigned) (hz / 1000000U), board_dcache_enabled() ? "on" : "off");

    if (board_sdram_halves_distinct())
    {
        item_add("SDRAM", ITEM_PASS, "64 MB at 0x68000000, both halves answer");
    }
    else
    {
        item_add("SDRAM", ITEM_FAIL, "upper 32 MB mirror the lower 32 MB");
    }

    int err = lcd_init();
    s_lcd_ok = (BOARD_OK == err);
    if (s_lcd_ok && (BOARD_OK == lcd_setup_result()))
    {
        item_add("Display", ITEM_PASS, "480 x 854 MIPI DSI, %u link errors", (unsigned) lcd_dsi_error_count());
    }
    else if (s_lcd_ok)
    {
        /* The display controller runs, but the panel did not confirm every set-up command. */
        item_add("Display", ITEM_FAIL, "panel set-up: %s, %u link errors", board_error_text(lcd_setup_result()),
                 (unsigned) lcd_dsi_error_count());
    }
    else
    {
        item_add("Display", ITEM_FAIL, "%s (FSP error %d). LCD on J58?", board_error_text(err), board_driver_error());
    }

    err        = touch_init();
    s_touch_ok = (BOARD_OK == err);
    appkit_touch_ready(s_touch_ok);
    if (s_touch_ok)
    {
        const touch_info_t * info = touch_info();

        item_add("Touch", ITEM_PASS, "GT%s fw 0x%04X at 0x%02X, %u x %u", info->product_id, (unsigned) info->firmware,
                 (unsigned) info->i2c_addr, (unsigned) info->x_max, (unsigned) info->y_max);
    }
    else
    {
        item_add("Touch", ITEM_FAIL, "%s (no GT911 at 0x14 or 0x5D)", board_error_text(err));
    }

    err         = camera_init();
    s_camera_ok = (BOARD_OK == err);

    camera_stats_t stats;
    camera_get_stats(&stats);
    if (s_camera_ok)
    {
        item_add("Camera", (0U == stats.verify_mismatches) ? ITEM_PASS : ITEM_FAIL,
                 "OV3640 id 0x%04X, %u register mismatches", (unsigned) stats.chip_id,
                 (unsigned) stats.verify_mismatches);
    }
    else if (BOARD_ERR_ID == err)
    {
        item_add("Camera", ITEM_FAIL, "unexpected chip id 0x%04X", (unsigned) stats.chip_id);
    }
    else
    {
        item_add("Camera", ITEM_FAIL, "%s. On J59? SW1-3 ON?", board_error_text(err));
    }

    /* Which addresses answer on the shared I2C bus (touch 0x14 or 0x5D, camera 0x3C). */
    char list[48];
    int  used  = 0;
    int  found = 0;

    list[0] = '\0';
    if (BOARD_OK == i2c_bus_init())
    {
        for (unsigned addr = 0x08U; addr < 0x78U; addr++)
        {
            if (i2c_bus_probe((uint8_t) addr))
            {
                found++;
                if (used < ((int) sizeof(list) - 6))
                {
                    used += fmt_snprintf(&list[used], sizeof(list) - (size_t) used, "0x%02X ", addr);
                }
            }
        }
    }

    item_add("I2C bus", (found > 0) ? ITEM_INFO : ITEM_FAIL, "%d device(s): %s", found, list);

    bool all_ok = true;
    for (int i = 0; i < s_item_count; i++)
    {
        all_ok = all_ok && (ITEM_FAIL != s_items[i].state);
    }

    board_led(BOARD_LED_GREEN, all_ok);
    board_led(BOARD_LED_RED, !all_ok);
    console_printf("Result: %s. Green LED = all passed, red LED = something failed.\n",
                   all_ok ? "ALL CHECKS PASSED" : "AT LEAST ONE CHECK FAILED");
    console_puts("Keys: 1 status, 2 lcd, 3 touch, 4 memory, 5 camera, r report, m memory test, t test pattern\n");
}

/*******************************************************************************************************************
 * Pages
 ******************************************************************************************************************/

typedef enum
{
    PAGE_STATUS = 0,
    PAGE_LCD,
    PAGE_TOUCH,
    PAGE_MEMORY,
    PAGE_CAMERA,
    PAGE_COUNT
} page_t;

static const char * const s_page_names[PAGE_COUNT] = {"STATUS", "LCD", "TOUCH", "MEMORY", "CAMERA"};

static int      s_page;
static uint32_t s_s1_count;
static uint32_t s_s2_count;

#define CONTENT_BOTTOM    (LCD_HEIGHT - APPKIT_TABS_H - 8)

/* --- STATUS ------------------------------------------------------------------------------------------------ */

static void page_status (appkit_frame_t * f)
{
    gfx_surface_t * s = &f->screen;
    int             y = APPKIT_TOP + 10;

    for (int i = 0; i < s_item_count; i++)
    {
        static const char * const tags[]   = {"INFO", "PASS", "FAIL"};
        const gfx_color_t         colors[] = {GFX_TEXT_DIM, GFX_GOOD, GFX_BAD};
        const item_t            * item     = &s_items[i];

        gfx_text(s, 16, y, &gfx_font_medium, GFX_TEXT, item->name);
        gfx_text_right(s, 464, y, &gfx_font_medium, colors[item->state], tags[item->state]);
        gfx_text(s, 16, y + 25, &gfx_font_small, GFX_TEXT_DIM, item->detail);
        y += 50;
    }

    /* Live values: proof that timer, buttons, interrupts and the touch panel are alive. */
    ui_panel(s, &UI_RECT(8, 548, 464, 244), "LIVE");

    char text[40];
    int  ly = 576;

    (void) fmt_snprintf(text, sizeof(text), "%u.%u s", (unsigned) (f->now_ms / 1000U),
                        (unsigned) ((f->now_ms % 1000U) / 100U));
    ly = ui_label_value(s, 24, ly, 432, "Up time", text, GFX_TEXT);

    (void) fmt_snprintf(text, sizeof(text), "%u.%u per second", (unsigned) (f->fps_x10 / 10U),
                        (unsigned) (f->fps_x10 % 10U));
    ly = ui_label_value(s, 24, ly, 432, "Screen updates", text, GFX_TEXT);

    (void) fmt_snprintf(text, sizeof(text), "%u", (unsigned) lcd_vsync_count());
    ly = ui_label_value(s, 24, ly, 432, "Vertical sync interrupts", text, GFX_TEXT);

    (void) fmt_snprintf(text, sizeof(text), "%u presses%s", (unsigned) s_s1_count,
                        board_button_down(BOARD_BUTTON_S1) ? ", held" : "");
    ly = ui_label_value(s, 24, ly, 432, "Button S1 (toggles the red LED)", text, GFX_TEXT);

    (void) fmt_snprintf(text, sizeof(text), "%u presses%s", (unsigned) s_s2_count,
                        board_button_down(BOARD_BUTTON_S2) ? ", held" : "");
    ly = ui_label_value(s, 24, ly, 432, "Button S2 (next page)", text, GFX_TEXT);

    (void) fmt_snprintf(text, sizeof(text), "%d", f->point_count);
    ly = ui_label_value(s, 24, ly, 432, "Fingers on the panel", text, GFX_TEXT);

    (void) fmt_snprintf(text, sizeof(text), "%u dropped", (unsigned) console_dropped());
    ly = ui_label_value(s, 24, ly, 432, "Console bytes", text, GFX_TEXT);

    gfx_text(s, 24, ly + 8, &gfx_font_small, GFX_TEXT_DIM, "The blue LED blinks while the main loop runs.");
    gfx_text(s, 24, ly + 26, &gfx_font_small, GFX_TEXT_DIM, "Key r on the serial console prints this report.");
}

/* --- LCD --------------------------------------------------------------------------------------------------- */

#define LCD_PATTERNS    (7)

static int s_lcd_pattern;

static void lcd_color_bars (gfx_surface_t * s)
{
    static const gfx_color_t bars[8] =
    {
        GFX_RGB(255, 255, 255), GFX_RGB(255, 255, 0), GFX_RGB(0, 255, 255), GFX_RGB(0, 255, 0),
        GFX_RGB(255, 0, 255),   GFX_RGB(255, 0, 0),   GFX_RGB(0, 0, 255),   GFX_RGB(0, 0, 0)
    };

    for (int i = 0; i < 8; i++)
    {
        gfx_fill_rect(s, i * 60, APPKIT_TOP, 60, 420, bars[i]);
    }

    /* Ramps: every step of a channel must be visible and must rise evenly from left to right. */
    for (int x = 0; x < 480; x++)
    {
        int level = (x * 255) / 479;

        gfx_fill_rect(s, x, 470, 1, 60, GFX_RGB(level, level, level));
        gfx_fill_rect(s, x, 540, 1, 60, GFX_RGB(level, 0, 0));
        gfx_fill_rect(s, x, 610, 1, 60, GFX_RGB(0, level, 0));
        gfx_fill_rect(s, x, 680, 1, 60, GFX_RGB(0, 0, level));
    }

    gfx_text_centered(s, 0, 756, 480, &gfx_font_small, GFX_TEXT,
                      "White Yellow Cyan Green Magenta Red Blue Black");
    gfx_text_centered(s, 0, 776, 480, &gfx_font_small, GFX_TEXT_DIM, "Tap the picture for the next pattern (1 of 7)");
}

static void lcd_geometry (gfx_surface_t * s)
{
    gfx_fill(s, GFX_BLACK);

    for (int x = 40; x < 480; x += 40)
    {
        gfx_fill_rect(s, x, 0, 1, 854, GFX_PANEL_HI);
    }

    for (int y = 27; y < 854; y += 40)
    {
        gfx_fill_rect(s, 0, y, 480, 1, GFX_PANEL_HI);
    }

    /* A circle only looks round if the pixels are square and no line is lost. */
    gfx_fill_circle(s, 240, 427, 200, GFX_WHITE);
    gfx_fill_circle(s, 240, 427, 198, GFX_BLACK);
    gfx_fill_rect(s, 240, 207, 1, 440, GFX_CYAN);
    gfx_fill_rect(s, 20, 427, 440, 1, GFX_CYAN);

    /* The outermost pixel rows and columns: white, then red one pixel further in. */
    gfx_rect(s, 0, 0, 480, 854, GFX_WHITE);
    gfx_rect(s, 1, 1, 478, 852, GFX_BAD);

    gfx_text(s, 8, 8, &gfx_font_small, GFX_TEXT, "TOP LEFT (0,0)");
    gfx_text_right(s, 472, 8, &gfx_font_small, GFX_TEXT, "TOP RIGHT (479,0)");
    gfx_text(s, 8, 830, &gfx_font_small, GFX_TEXT, "BOTTOM LEFT (0,853)");
    gfx_text_right(s, 472, 830, &gfx_font_small, GFX_TEXT, "BOTTOM RIGHT");
    gfx_text_centered(s, 0, 380, 480, &gfx_font_medium, GFX_TEXT, "480 x 854");
    gfx_text_centered(s, 0, 440, 480, &gfx_font_small, GFX_TEXT_DIM, "white frame = outermost pixels");
    gfx_text_centered(s, 0, 460, 480, &gfx_font_small, GFX_TEXT_DIM, "tap for the next pattern (2 of 7)");
}

/* Returns true if the page filled the whole screen (no title bar and no tabs then). */
static bool page_lcd (appkit_frame_t * f)
{
    static const gfx_color_t   solid[5]    = {GFX_RGB(255, 0, 0), GFX_RGB(0, 255, 0), GFX_RGB(0, 0, 255), GFX_WHITE, GFX_BLACK};
    static const char * const  names[5]    = {"RED", "GREEN", "BLUE", "WHITE", "BLACK"};
    gfx_surface_t            * s           = &f->screen;
    bool                       full_screen = (s_lcd_pattern > 0);

    /* A tap advances. On pattern 0 only taps on the picture count, so that the tabs stay usable. */
    if (f->touch.pressed && (full_screen || ((f->touch.y > APPKIT_TOP) && (f->touch.y < CONTENT_BOTTOM))))
    {
        s_lcd_pattern = (s_lcd_pattern + 1) % LCD_PATTERNS;
        full_screen   = (s_lcd_pattern > 0);
    }

    if (0 == s_lcd_pattern)
    {
        lcd_color_bars(s);
    }
    else if (1 == s_lcd_pattern)
    {
        lcd_geometry(s);
    }
    else
    {
        char text[48];
        int  index = s_lcd_pattern - 2;

        /* One colour on every pixel: a pixel that stays dark or lit stands out. */
        gfx_fill(s, solid[index]);
        (void) fmt_snprintf(text, sizeof(text), "%s  tap for the next (%d of 7)", names[index], s_lcd_pattern + 1);
        gfx_text_centered(s, 0, 419, 480, &gfx_font_small, (3 == index) ? GFX_RGB(160, 160, 160) : GFX_RGB(96, 96, 96),
                          text);
    }

    return full_screen;
}

/* --- TOUCH ------------------------------------------------------------------------------------------------- */

#define TRAIL_MAX    (800)

static touch_point_t s_trail[TRAIL_MAX];
static uint8_t       s_trail_finger[TRAIL_MAX];
static int           s_trail_count;
static int           s_trail_next;

static void page_touch (appkit_frame_t * f)
{
    static const gfx_color_t finger_colors[TOUCH_MAX_POINTS] = {GFX_ACCENT, GFX_GOOD, GFX_WARN, GFX_MAGENTA, GFX_CYAN};
    gfx_surface_t          * s    = &f->screen;
    const touch_info_t     * info = touch_info();
    char                     text[64];

    if (!s_touch_ok)
    {
        static const char * const lines[] =
        {
            "No GT911 answered at I2C address 0x14 or 0x5D.",
            "The touch controller sits on the LCD board (J58)",
            "and shares the I2C bus with the camera.",
            "Check the ribbon cable and reseat the LCD board."
        };

        appkit_message(f, 120, "TOUCH CONTROLLER NOT FOUND", lines, 4, GFX_BAD);

        return;
    }

    if (ui_button(s, &f->touch, &UI_RECT(372, APPKIT_TOP + 8, 100, 40), "CLEAR", false))
    {
        s_trail_count = 0;
        s_trail_next  = 0;
    }

    (void) fmt_snprintf(text, sizeof(text), "GT%s  firmware 0x%04X  I2C 0x%02X", info->product_id,
                        (unsigned) info->firmware, (unsigned) info->i2c_addr);
    gfx_text(s, 12, APPKIT_TOP + 8, &gfx_font_small, GFX_TEXT_DIM, text);
    (void) fmt_snprintf(text, sizeof(text), "range %u x %u, up to five fingers", (unsigned) info->x_max,
                        (unsigned) info->y_max);
    gfx_text(s, 12, APPKIT_TOP + 28, &gfx_font_small, GFX_TEXT_DIM, text);

    /* Remember where the fingers have been. */
    for (int i = 0; i < f->point_count; i++)
    {
        s_trail[s_trail_next]        = f->points[i];
        s_trail_finger[s_trail_next] = (uint8_t) i;
        s_trail_next                 = (s_trail_next + 1) % TRAIL_MAX;
        if (s_trail_count < TRAIL_MAX)
        {
            s_trail_count++;
        }
    }

    for (int i = 0; i < s_trail_count; i++)
    {
        gfx_fill_rect(s, s_trail[i].x - 2, s_trail[i].y - 2, 5, 5, finger_colors[s_trail_finger[i]]);
    }

    /* Cross hairs and coordinates of the fingers that are down right now. */
    for (int i = 0; i < f->point_count; i++)
    {
        int x = f->points[i].x;
        int y = f->points[i].y;

        gfx_fill_rect(s, 0, y, 480, 1, finger_colors[i]);
        gfx_fill_rect(s, x, APPKIT_TOP, 1, CONTENT_BOTTOM - APPKIT_TOP, finger_colors[i]);
        gfx_fill_circle(s, x, y, 14, finger_colors[i]);

        (void) fmt_snprintf(text, sizeof(text), "finger %d  x %3d  y %3d", i + 1, x, y);
        gfx_text(s, 12, APPKIT_TOP + 56 + (i * 26), &gfx_font_medium, finger_colors[i], text);
    }

    if (0 == f->point_count)
    {
        gfx_text(s, 12, APPKIT_TOP + 56, &gfx_font_medium, GFX_TEXT_DIM, "no finger");
    }
}

/* --- MEMORY ------------------------------------------------------------------------------------------------ */

typedef enum
{
    MEM_IDLE = 0,
    MEM_ADDRESS,
    MEM_FILL_A,
    MEM_VERIFY_A,
    MEM_FILL_B,
    MEM_VERIFY_B,
    MEM_BENCH,
    MEM_DONE
} mem_phase_t;

#define MEM_CHUNK_BYTES    (2U * 1024U * 1024U)     /* work done between two screen updates */
#define MEM_BENCH_BYTES    (4U * 1024U * 1024U)
#define MEM_SEED_A         (0x00000000U)
#define MEM_SEED_B         (0xFFFFFFFFU)            /* every bit inverted compared with pass A */

static struct
{
    mem_phase_t phase;
    uint32_t  * base;
    uint32_t    bytes;
    uint32_t    done;                  /* bytes finished in the current phase   */
    uint32_t    us;                    /* time spent in the current phase       */
    uint32_t    address_bad;           /* result of the address line test       */
    uint32_t    errors[2];             /* wrong words in pass A and B           */
    uint32_t    first_bad[2];
    uint32_t    speed_x10[4];          /* MB/s times ten: write, read with cache on, write, read with cache off */
    bool        have_result;
} s_mem;

static uint32_t mb_per_s_x10 (uint32_t bytes, uint32_t us)
{
    if (0U == us)
    {
        us = 1U;
    }

    return (uint32_t) (((uint64_t) bytes * 10000000U) / ((uint64_t) us * 1048576U));
}

/* Writes everything that is still in the data cache to the memory chip and empties the cache, so that the
 * next read really comes from the chip. */
static void mem_flush_cache (void)
{
    if (board_dcache_enabled())
    {
        board_dcache_set(false);
        board_dcache_set(true);
    }
}

static void mem_start (void)
{
    memset(&s_mem, 0, sizeof(s_mem));
    s_mem.base  = board_scratch_memory(&s_mem.bytes);
    s_mem.phase = MEM_ADDRESS;
    console_printf("Memory test on %u MB at 0x%08X\n", (unsigned) (s_mem.bytes >> 20),
                   (unsigned) (uintptr_t) s_mem.base);
}

static void mem_report (void)
{
    console_printf("  address lines: %s (mask 0x%08X)\n", (0U == s_mem.address_bad) ? "PASS" : "FAIL",
                   (unsigned) s_mem.address_bad);
    for (int i = 0; i < 2; i++)
    {
        console_printf("  pattern %c: %s, %u wrong words", 'A' + i, (0U == s_mem.errors[i]) ? "PASS" : "FAIL",
                       (unsigned) s_mem.errors[i]);
        if (0U != s_mem.errors[i])
        {
            console_printf(", first at word %u", (unsigned) s_mem.first_bad[i]);
        }

        console_puts("\n");
    }

    console_printf("  cache on:  write %u.%u MB/s, read %u.%u MB/s\n", (unsigned) (s_mem.speed_x10[0] / 10U),
                   (unsigned) (s_mem.speed_x10[0] % 10U), (unsigned) (s_mem.speed_x10[1] / 10U),
                   (unsigned) (s_mem.speed_x10[1] % 10U));
    console_printf("  cache off: write %u.%u MB/s, read %u.%u MB/s\n", (unsigned) (s_mem.speed_x10[2] / 10U),
                   (unsigned) (s_mem.speed_x10[2] % 10U), (unsigned) (s_mem.speed_x10[3] / 10U),
                   (unsigned) (s_mem.speed_x10[3] % 10U));
}

/* One slice of the test. Called once per screen update so that the display stays alive. */
static void mem_step (void)
{
    uint32_t   chunk  = s_mem.bytes - s_mem.done;
    uint32_t * p      = &s_mem.base[s_mem.done / 4U];
    uint32_t   offset = s_mem.done / 4U;
    uint32_t   t0;

    if (chunk > MEM_CHUNK_BYTES)
    {
        chunk = MEM_CHUNK_BYTES;
    }

    switch (s_mem.phase)
    {
        case MEM_ADDRESS:
        {
            memtest_address_write(s_mem.base, s_mem.bytes);
            mem_flush_cache();
            s_mem.address_bad = memtest_address_check(s_mem.base, s_mem.bytes);
            s_mem.phase       = MEM_FILL_A;
            break;
        }

        case MEM_FILL_A:
        case MEM_FILL_B:
        {
            /* The seed is combined with the word index of the whole region, so every word differs. */
            uint32_t seed = (MEM_FILL_A == s_mem.phase) ? MEM_SEED_A : MEM_SEED_B;

            t0 = board_micros();
            memtest_fill(p, chunk / 4U, seed + (offset * 2654435761U));
            s_mem.us   += board_micros() - t0;
            s_mem.done += chunk;

            if (s_mem.done >= s_mem.bytes)
            {
                if (MEM_FILL_A == s_mem.phase)
                {
                    s_mem.speed_x10[0] = mb_per_s_x10(s_mem.bytes, s_mem.us);
                }

                mem_flush_cache();
                s_mem.phase = (MEM_FILL_A == s_mem.phase) ? MEM_VERIFY_A : MEM_VERIFY_B;
                s_mem.done  = 0U;
                s_mem.us    = 0U;
            }

            break;
        }

        case MEM_VERIFY_A:
        case MEM_VERIFY_B:
        {
            int      pass  = (MEM_VERIFY_A == s_mem.phase) ? 0 : 1;
            uint32_t seed  = (0 == pass) ? MEM_SEED_A : MEM_SEED_B;
            uint32_t first = 0U;
            uint32_t wrong;

            t0          = board_micros();
            wrong       = memtest_verify(p, chunk / 4U, seed + (offset * 2654435761U), &first);
            s_mem.us   += board_micros() - t0;
            s_mem.done += chunk;

            if ((0U != wrong) && (0U == s_mem.errors[pass]))
            {
                s_mem.first_bad[pass] = offset + first;
            }

            s_mem.errors[pass] += wrong;

            if (s_mem.done >= s_mem.bytes)
            {
                if (0 == pass)
                {
                    s_mem.speed_x10[1] = mb_per_s_x10(s_mem.bytes, s_mem.us);
                }

                s_mem.phase = (0 == pass) ? MEM_FILL_B : MEM_BENCH;
                s_mem.done  = 0U;
                s_mem.us    = 0U;
            }

            break;
        }

        case MEM_BENCH:
        {
            /* The same two loops again on 4 MB with the data cache switched off. */
            bool     cache = board_dcache_enabled();
            uint32_t bytes = (s_mem.bytes < MEM_BENCH_BYTES) ? s_mem.bytes : MEM_BENCH_BYTES;
            uint32_t first = 0U;

            board_dcache_set(false);
            t0 = board_micros();
            memtest_fill(s_mem.base, bytes / 4U, MEM_SEED_A);
            s_mem.speed_x10[2] = mb_per_s_x10(bytes, board_micros() - t0);
            t0 = board_micros();
            (void) memtest_verify(s_mem.base, bytes / 4U, MEM_SEED_A, &first);
            s_mem.speed_x10[3] = mb_per_s_x10(bytes, board_micros() - t0);
            board_dcache_set(cache);

            s_mem.phase       = MEM_DONE;
            s_mem.have_result = true;
            mem_report();
            break;
        }

        default:
        {
            break;
        }
    }
}

static void page_memory (appkit_frame_t * f)
{
    static const char * const phase_names[] =
    {
        "idle", "address lines", "pattern A: write", "pattern A: read back", "pattern B: write",
        "pattern B: read back", "speed with cache off", "finished"
    };
    static const char * const speed_names[4] =
    {
        "Write, data cache on", "Read and compare, cache on", "Write, data cache off", "Read and compare, cache off"
    };
    gfx_surface_t * s       = &f->screen;
    bool            running = (MEM_IDLE != s_mem.phase) && (MEM_DONE != s_mem.phase);
    char            text[64];
    int             y = APPKIT_TOP + 12;

    gfx_text(s, 16, y, &gfx_font_small, GFX_TEXT_DIM, "Tests the upper 32 MB of the SDRAM. The firmware does");
    gfx_text(s, 16, y + 18, &gfx_font_small, GFX_TEXT_DIM, "not use that half, the screen lives in the lower one.");
    y += 48;

    if (ui_button(s, &f->touch, &UI_RECT(16, y, 448, 56), running ? "RUNNING" : "RUN MEMORY TEST", running) &&
        !running)
    {
        mem_start();
        running = true;
    }

    y += 72;

    if (running)
    {
        int phase_index = (int) s_mem.phase;

        (void) fmt_snprintf(text, sizeof(text), "Step: %s", phase_names[phase_index]);
        gfx_text(s, 16, y, &gfx_font_medium, GFX_TEXT, text);
        ui_bar(s, &UI_RECT(16, y + 34, 448, 18), (int) (s_mem.done >> 20), (int) (s_mem.bytes >> 20), GFX_ACCENT);
    }
    else if (!s_mem.have_result)
    {
        gfx_text(s, 16, y, &gfx_font_medium, GFX_TEXT_DIM, "No result yet.");
    }
    else
    {
        bool pass = (0U == s_mem.address_bad) && (0U == s_mem.errors[0]) && (0U == s_mem.errors[1]);

        gfx_text(s, 16, y, &gfx_font_large, pass ? GFX_GOOD : GFX_BAD, pass ? "MEMORY OK" : "MEMORY FAULT");
    }

    y += 70;

    if (s_mem.have_result)
    {
        uint32_t top = 1U;

        ui_panel(s, &UI_RECT(8, y, 464, 108), "RESULT");
        (void) fmt_snprintf(text, sizeof(text), "%s", (0U == s_mem.address_bad) ? "PASS" : "FAIL");
        (void) ui_label_value(s, 24, y + 30, 432, "Address lines A2 to A24", text,
                              (0U == s_mem.address_bad) ? GFX_GOOD : GFX_BAD);
        for (int i = 0; i < 2; i++)
        {
            (void) fmt_snprintf(text, sizeof(text), "%u wrong of %u words", (unsigned) s_mem.errors[i],
                                (unsigned) (s_mem.bytes / 4U));
            (void) ui_label_value(s, 24, y + 54 + (i * 24), 432, (0 == i) ? "Pattern A" : "Pattern B (inverted)", text,
                                  (0U == s_mem.errors[i]) ? GFX_GOOD : GFX_BAD);
        }

        y += 124;
        ui_panel(s, &UI_RECT(8, y, 464, 236), "SPEED IN MB/s");

        for (int i = 0; i < 4; i++)
        {
            if (s_mem.speed_x10[i] > top)
            {
                top = s_mem.speed_x10[i];
            }
        }

        for (int i = 0; i < 4; i++)
        {
            int row = y + 30 + (i * 50);

            (void) fmt_snprintf(text, sizeof(text), "%u.%u", (unsigned) (s_mem.speed_x10[i] / 10U),
                                (unsigned) (s_mem.speed_x10[i] % 10U));
            (void) ui_label_value(s, 24, row, 432, speed_names[i], text, GFX_TEXT);
            ui_bar(s, &UI_RECT(24, row + 22, 432, 12), (int) s_mem.speed_x10[i], (int) top,
                   (i < 2) ? GFX_GOOD : GFX_WARN);
        }
    }
}

/* --- CAMERA ------------------------------------------------------------------------------------------------ */

#define BAR_TOLERANCE    (8)           /* allowed difference per colour component */

static uint16_t       s_preview[VIS_PREVIEW_WIDTH * VIS_PREVIEW_HEIGHT] BOARD_SDRAM_NOINIT;
static bool           s_have_preview;
static rate_meter_t   s_camera_rate;
static duration_avg_t s_convert_time;
static int            s_bar_deviation[8];
static bool           s_bars_checked;

/* Compares the centre of each of the eight colour bars with the colour the sensor is specified to send.
 * This checks all eight data lines and the byte order of the capture unit with known data. */
static void check_bars (const uint8_t * frame)
{
    for (int bar = 0; bar < 8; bar++)
    {
        int     sum_y  = 0;
        int     sum_cb = 0;
        int     sum_cr = 0;
        int     x0     = (bar * 80) + 32;       /* 16 pixels around the middle of the bar */
        uint8_t want_y;
        uint8_t want_cb;
        uint8_t want_cr;

        for (int row = 232; row < 248; row++)
        {
            const uint8_t * p = &frame[(row * CAMERA_WIDTH * 2) + (x0 * 2)];

            for (int pair = 0; pair < 8; pair++)
            {
                sum_cb += p[0];
                sum_y  += p[1] + p[3];
                sum_cr += p[2];
                p      += 4;
            }
        }

        camera_test_bar(bar, &want_y, &want_cb, &want_cr);

        int dy  = (sum_y / 256) - want_y;
        int dcb = (sum_cb / 128) - want_cb;
        int dcr = (sum_cr / 128) - want_cr;

        dy  = (dy < 0) ? -dy : dy;
        dcb = (dcb < 0) ? -dcb : dcb;
        dcr = (dcr < 0) ? -dcr : dcr;

        s_bar_deviation[bar] = (dy > dcb) ? ((dy > dcr) ? dy : dcr) : ((dcb > dcr) ? dcb : dcr);
    }

    s_bars_checked = true;
}

static void camera_toggle_pattern (void)
{
    camera_stats_t stats;

    camera_get_stats(&stats);

    int err = camera_set_test_pattern(!stats.test_pattern);

    s_bars_checked = false;
    console_printf("Camera test pattern %s: %s\n", stats.test_pattern ? "off" : "on", board_error_text(err));
}

static void page_camera (appkit_frame_t * f)
{
    gfx_surface_t * s = &f->screen;
    camera_stats_t  stats;
    char            text[64];

    if (!s_camera_ok)
    {
        appkit_camera_missing(f, 120);

        return;
    }

    const uint8_t * frame = camera_acquire(0U);

    if (0 != frame)
    {
        uint32_t t0 = board_micros();

        vis_yuv_to_rgb565_preview(frame, s_preview, VIS_PREVIEW_WIDTH, false);
        duration_add(&s_convert_time, board_micros() - t0);

        camera_get_stats(&stats);
        if (stats.test_pattern)
        {
            check_bars(frame);
        }

        camera_release();
        rate_meter_event(&s_camera_rate, f->now_ms);
        s_have_preview = true;
    }

    (void) rate_meter_update(&s_camera_rate, f->now_ms);
    camera_get_stats(&stats);

    if (s_have_preview)
    {
        gfx_blit_rgb565(s, 0, APPKIT_TOP, s_preview, VIS_PREVIEW_WIDTH, VIS_PREVIEW_HEIGHT, VIS_PREVIEW_WIDTH);
    }
    else
    {
        gfx_text_centered(s, 0, APPKIT_TOP + 170, 480, &gfx_font_medium, GFX_TEXT_DIM, "waiting for the first frame");
    }

    int y = APPKIT_TOP + VIS_PREVIEW_HEIGHT + 10;

    ui_panel(s, &UI_RECT(8, y, 464, 148), "CAPTURE");
    (void) fmt_snprintf(text, sizeof(text), "%u.%u per second, %u total", (unsigned) (s_camera_rate.per_second_x10 / 10U),
                        (unsigned) (s_camera_rate.per_second_x10 % 10U), (unsigned) stats.frames);
    (void) ui_label_value(s, 24, y + 30, 432, "Frames from the sensor", text, GFX_TEXT);
    (void) fmt_snprintf(text, sizeof(text), "%u / %u", (unsigned) stats.errors, (unsigned) stats.restarts);
    (void) ui_label_value(s, 24, y + 52, 432, "Capture errors / restarts", text,
                          ((0U == stats.errors) && (0U == stats.restarts)) ? GFX_GOOD : GFX_WARN);
    (void) fmt_snprintf(text, sizeof(text), "%u (kinds 0x%08X)", (unsigned) stats.sync_events,
                        (unsigned) stats.event_kinds);
    (void) ui_label_value(s, 24, y + 74, 432, "Sync events of the capture unit", text, GFX_TEXT);
    (void) fmt_snprintf(text, sizeof(text), "%u us", (unsigned) s_convert_time.average_us);
    (void) ui_label_value(s, 24, y + 96, 432, "YCbCr to RGB565 and 4:3 downscale", text, GFX_TEXT);
    (void) ui_label_value(s, 24, y + 118, 432, "Data cache", board_dcache_enabled() ? "on" : "off",
                          board_dcache_enabled() ? GFX_GOOD : GFX_WARN);

    y += 158;
    ui_panel(s, &UI_RECT(8, y, 464, 92), "SENSOR TEST PATTERN");

    if (!stats.test_pattern)
    {
        gfx_text(s, 24, y + 32, &gfx_font_small, GFX_TEXT_DIM, "Off. Switch it on to replace the picture with eight");
        gfx_text(s, 24, y + 52, &gfx_font_small, GFX_TEXT_DIM, "colour bars generated inside the sensor.");
    }
    else if (!s_bars_checked)
    {
        gfx_text(s, 24, y + 32, &gfx_font_small, GFX_TEXT_DIM, "waiting for a frame with the pattern");
    }
    else
    {
        int worst = 0;

        for (int bar = 0; bar < 8; bar++)
        {
            bool ok = (s_bar_deviation[bar] <= BAR_TOLERANCE);

            if (s_bar_deviation[bar] > worst)
            {
                worst = s_bar_deviation[bar];
            }

            (void) fmt_snprintf(text, sizeof(text), "%d", s_bar_deviation[bar]);
            gfx_fill_rect(s, 24 + (bar * 54), y + 30, 48, 24, ok ? GFX_GOOD : GFX_BAD);
            gfx_text_centered(s, 24 + (bar * 54), y + 34, 48, &gfx_font_small, GFX_BLACK, text);
        }

        (void) fmt_snprintf(text, sizeof(text), "%s: largest colour difference %d (limit %d)",
                            (worst <= BAR_TOLERANCE) ? "PASS" : "FAIL", worst, BAR_TOLERANCE);
        gfx_text(s, 24, y + 64, &gfx_font_small, (worst <= BAR_TOLERANCE) ? GFX_GOOD : GFX_BAD, text);
    }

    y += 102;

    if (ui_button(s, &f->touch, &UI_RECT(8, y, 228, 48), "TEST PATTERN", stats.test_pattern))
    {
        camera_toggle_pattern();
    }

    if (ui_button(s, &f->touch, &UI_RECT(244, y, 228, 48), "DATA CACHE", board_dcache_enabled()))
    {
        board_dcache_set(!board_dcache_enabled());
        console_printf("Data cache %s\n", board_dcache_enabled() ? "on" : "off");
    }
}

/*******************************************************************************************************************
 * Application entry points
 ******************************************************************************************************************/

void app_init (void)
{
    run_checks();

    if (!s_lcd_ok)
    {
        console_puts("The display did not start. The console keys still work.\n");
    }
}

static void handle_console (void)
{
    int c = console_getc();

    if ((c >= '1') && (c <= '5'))
    {
        s_page = c - '1';
        console_printf("Page %s\n", s_page_names[s_page]);
    }
    else if ('r' == c)
    {
        static const char * const tags[] = {"INFO", "PASS", "FAIL"};

        for (int i = 0; i < s_item_count; i++)
        {
            console_printf("[%s] %-10s %s\n", tags[s_items[i].state], s_items[i].name, s_items[i].detail);
        }
    }
    else if ('m' == c)
    {
        if ((MEM_IDLE == s_mem.phase) || (MEM_DONE == s_mem.phase))
        {
            mem_start();
        }
    }
    else if (('t' == c) && s_camera_ok)
    {
        camera_toggle_pattern();
    }
    else
    {
        /* other keys are ignored */
    }
}

void app_step (void)
{
    static appkit_frame_t frame;       /* static: the touch state must survive from frame to frame */
    static uint32_t       blink_ms;

    appkit_begin(&frame);

    handle_console();

    if (board_button_pressed(BOARD_BUTTON_S1))
    {
        s_s1_count++;
        board_led_toggle(BOARD_LED_RED);
    }

    if (board_button_pressed(BOARD_BUTTON_S2))
    {
        s_s2_count++;
        s_page        = (s_page + 1) % PAGE_COUNT;
        s_lcd_pattern = 0;
    }

    if ((frame.now_ms - blink_ms) >= 500U)
    {
        blink_ms = frame.now_ms;
        board_led_toggle(BOARD_LED_BLUE);
    }

    if ((MEM_IDLE != s_mem.phase) && (MEM_DONE != s_mem.phase))
    {
        mem_step();
    }

    gfx_surface_t * s           = &frame.screen;
    bool            full_screen = false;

    gfx_fill(s, GFX_BG);

    switch (s_page)
    {
        case PAGE_STATUS:
        {
            page_status(&frame);
            break;
        }

        case PAGE_LCD:
        {
            full_screen = page_lcd(&frame);
            break;
        }

        case PAGE_TOUCH:
        {
            page_touch(&frame);
            break;
        }

        case PAGE_MEMORY:
        {
            page_memory(&frame);
            break;
        }

        default:
        {
            page_camera(&frame);
            break;
        }
    }

    if (!full_screen)
    {
        int page = ui_tabs(s, &frame.touch, LCD_HEIGHT - APPKIT_TABS_H - 2, APPKIT_TABS_H, s_page_names, PAGE_COUNT,
                           s_page);

        if (page != s_page)
        {
            s_page        = page;
            s_lcd_pattern = 0;
        }

        (void) appkit_header(&frame, "EK-RA8D1 BRING-UP");
    }

    if (s_lcd_ok)
    {
        appkit_end(&frame);
    }
    else
    {
        board_delay_ms(16U);
    }
}
