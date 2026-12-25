/*
 * sim.c - host implementation of the board interface, see sim.h
 *
 * Time is simulated and deterministic: it only moves when the application
 * calls a function that would take time on the board (a delay, a frame
 * presentation, a camera wait, a time query). Two runs of the same test
 * therefore produce identical output.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board/board.h"
#include "board/camera.h"
#include "board/console.h"
#include "board/i2c_bus.h"
#include "board/lcd.h"
#include "board/touch.h"
#include "sim.h"

typedef struct
{
    uint16_t reg;
    uint8_t  value;
} ov3640_reg_t;

#include "board/ov3640_tables.h"

#define SIM_FRAME_US         (16667U)  /* LCD refresh period                     */
#define SIM_CAMERA_US        (66667U)  /* camera frame period (15 frames/second) */
#define SIM_QUERY_US         (20U)     /* time a clock query "costs"             */
#define SIM_CONSOLE_BYTES    (1U << 20)

static uint64_t s_time_us;

static uint16_t s_fb[2][LCD_WIDTH * LCD_HEIGHT];
static uint32_t s_back = 1U;
static uint32_t s_presents;

static bool s_led[3];
static int  s_button_events[2];
static bool s_dcache = true;
static int  s_driver_error;

static char     s_console[SIM_CONSOLE_BYTES];
static uint32_t s_console_len;
static char     s_console_in[256];
static uint32_t s_console_in_len;
static uint32_t s_console_in_pos;

static bool s_touch_down;
static int  s_touch_x;
static int  s_touch_y;

static bool           s_camera_present = true;
static bool           s_camera_open;
static bool           s_camera_pattern;
static sim_scene_t    s_scene;
static const uint8_t * s_image;
static int            s_image_size;
static uint8_t        s_frame[CAMERA_FRAME_BYTES];
static uint32_t       s_camera_frames;
static uint64_t       s_camera_next_us;

/*******************************************************************************************************************
 * Simulator controls
 ******************************************************************************************************************/

void sim_reset (void)
{
    s_time_us = 0U;
    memset(s_fb, 0, sizeof(s_fb));
    s_back     = 1U;
    s_presents = 0U;
    memset(s_led, 0, sizeof(s_led));
    memset(s_button_events, 0, sizeof(s_button_events));
    s_dcache         = true;
    s_driver_error   = 0;
    s_console_len    = 0U;
    s_console[0]     = '\0';
    s_console_in_len = 0U;
    s_console_in_pos = 0U;
    s_touch_down     = false;
    s_camera_present = true;
    s_camera_open    = false;
    s_camera_pattern = false;
    s_scene          = SIM_SCENE_MOTION;
    s_image          = NULL;
    s_image_size     = 0;
    s_camera_frames  = 0U;
    s_camera_next_us = 0U;
}

void sim_touch (bool down, int x, int y)
{
    s_touch_down = down;
    s_touch_x    = x;
    s_touch_y    = y;
}

void sim_button_press (int button)
{
    if ((button >= 0) && (button < 2))
    {
        s_button_events[button]++;
    }
}

void sim_console_input (const char * text)
{
    size_t len = strlen(text);

    if (len > sizeof(s_console_in))
    {
        len = sizeof(s_console_in);
    }

    memcpy(s_console_in, text, len);
    s_console_in_len = (uint32_t) len;
    s_console_in_pos = 0U;
}

void sim_camera_present (bool present)
{
    s_camera_present = present;
}

void sim_camera_scene (sim_scene_t scene)
{
    s_scene = scene;
}

void sim_camera_image (const uint8_t * gray, int size)
{
    s_image      = gray;
    s_image_size = size;
}

const uint16_t * sim_lcd_front (void)
{
    return s_fb[s_back ^ 1U];
}

int sim_lcd_save_ppm (const char * path)
{
    const uint16_t * fb = sim_lcd_front();
    FILE           * f  = fopen(path, "wb");

    if (NULL == f)
    {
        return -1;
    }

    fprintf(f, "P6\n%d %d\n255\n", LCD_WIDTH, LCD_HEIGHT);
    for (int i = 0; i < (LCD_WIDTH * LCD_HEIGHT); i++)
    {
        unsigned      p      = fb[i];
        unsigned      r5     = (p >> 11) & 0x1FU;
        unsigned      g6     = (p >> 5) & 0x3FU;
        unsigned      b5     = p & 0x1FU;
        unsigned char rgb[3] =
        {
            (unsigned char) ((r5 << 3) | (r5 >> 2)),
            (unsigned char) ((g6 << 2) | (g6 >> 4)),
            (unsigned char) ((b5 << 3) | (b5 >> 2))
        };

        fwrite(rgb, 1, 3, f);
    }

    fclose(f);

    return 0;
}

bool sim_led_state (int led)
{
    return ((led >= 0) && (led < 3)) ? s_led[led] : false;
}

const char * sim_console_output (void)
{
    return s_console;
}

uint32_t sim_present_count (void)
{
    return s_presents;
}

/*******************************************************************************************************************
 * board.h
 ******************************************************************************************************************/

void board_init (void)
{
}

uint32_t board_millis (void)
{
    s_time_us += SIM_QUERY_US;

    return (uint32_t) (s_time_us / 1000U);
}

uint32_t board_micros (void)
{
    s_time_us += SIM_QUERY_US;

    return (uint32_t) s_time_us;
}

void board_delay_ms (uint32_t ms)
{
    s_time_us += (uint64_t) ms * 1000U;
}

void board_delay_us (uint32_t us)
{
    s_time_us += us;
}

uint32_t board_cpu_hz (void)
{
    return 480000000U;
}

void board_led (board_led_t led, bool on)
{
    if ((int) led < 3)
    {
        s_led[led] = on;
    }
}

void board_led_toggle (board_led_t led)
{
    if ((int) led < 3)
    {
        s_led[led] = !s_led[led];
    }
}

bool board_button_pressed (board_button_t button)
{
    if (((int) button < 2) && (s_button_events[button] > 0))
    {
        s_button_events[button]--;

        return true;
    }

    return false;
}

bool board_button_down (board_button_t button)
{
    (void) button;

    return false;
}

bool board_dcache_enabled (void)
{
    return s_dcache;
}

void board_dcache_set (bool on)
{
    s_dcache = on;
}

void board_cache_clean (const void * addr, uint32_t bytes)
{
    (void) addr;
    (void) bytes;
}

void board_cache_invalidate (const void * addr, uint32_t bytes)
{
    (void) addr;
    (void) bytes;
}

const char * board_fsp_version (void)
{
    return "host";
}

uint32_t * board_scratch_memory (uint32_t * bytes)
{
    /* 1 MB is plenty to exercise the test code on a PC. */
    static uint32_t scratch[(1024U * 1024U) / 4U];

    *bytes = (uint32_t) sizeof(scratch);

    return scratch;
}

bool board_sdram_halves_distinct (void)
{
    return true;
}

int board_driver_error (void)
{
    return s_driver_error;
}

void board_set_driver_error (int fsp_err)
{
    s_driver_error = fsp_err;
}

const char * board_error_text (int board_err)
{
    switch (board_err)
    {
        case BOARD_OK:
        {
            return "ok";
        }

        case BOARD_ERR_TIMEOUT:
        {
            return "timeout";
        }

        case BOARD_ERR_NACK:
        {
            return "no answer on I2C";
        }

        case BOARD_ERR_DRIVER:
        {
            return "driver call failed";
        }

        case BOARD_ERR_ID:
        {
            return "unexpected device id";
        }

        case BOARD_ERR_VERIFY:
        {
            return "read back mismatch";
        }

        case BOARD_ERR_STATE:
        {
            return "wrong state";
        }

        default:
        {
            return "unknown error";
        }
    }
}

void board_fatal (const char * what, int code)
{
    fprintf(stderr, "FATAL %s (code %d)\n", what, code);
    exit(2);
}

/*******************************************************************************************************************
 * console.h
 ******************************************************************************************************************/

void console_init (void)
{
}

void console_write (const char * data, uint32_t len)
{
    if ((s_console_len + len + 1U) < SIM_CONSOLE_BYTES)
    {
        memcpy(&s_console[s_console_len], data, len);
        s_console_len           += len;
        s_console[s_console_len] = '\0';
    }

    if (NULL != getenv("SIM_ECHO"))
    {
        fwrite(data, 1, len, stdout);
    }
}

void console_puts (const char * text)
{
    console_write(text, (uint32_t) strlen(text));
}

void console_printf (const char * format, ...)
{
    char    text[256];
    va_list ap;

    va_start(ap, format);
    int len = fmt_vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);

    if (len > (int) (sizeof(text) - 1U))
    {
        len = (int) (sizeof(text) - 1U);
    }

    console_write(text, (uint32_t) len);
}

int console_getc (void)
{
    if (s_console_in_pos < s_console_in_len)
    {
        return (unsigned char) s_console_in[s_console_in_pos++];
    }

    return -1;
}

void console_flush (uint32_t timeout_ms)
{
    (void) timeout_ms;
}

uint32_t console_dropped (void)
{
    return 0U;
}

void console_panic_puts (const char * text)
{
    console_puts(text);
}

/*******************************************************************************************************************
 * i2c_bus.h
 ******************************************************************************************************************/

int i2c_bus_init (void)
{
    return BOARD_OK;
}

int i2c_bus_write (uint8_t addr, const uint8_t * data, uint32_t len)
{
    (void) data;
    (void) len;

    return i2c_bus_probe(addr) ? BOARD_OK : BOARD_ERR_NACK;
}

int i2c_bus_read (uint8_t addr, uint8_t * data, uint32_t len)
{
    memset(data, 0, len);

    return i2c_bus_probe(addr) ? BOARD_OK : BOARD_ERR_NACK;
}

int i2c_bus_write_read (uint8_t addr, const uint8_t * wdata, uint32_t wlen, uint8_t * rdata, uint32_t rlen)
{
    (void) wdata;
    (void) wlen;

    return i2c_bus_read(addr, rdata, rlen);
}

bool i2c_bus_probe (uint8_t addr)
{
    return (0x14U == addr) || ((0x3CU == addr) && s_camera_present);
}

/*******************************************************************************************************************
 * lcd.h
 ******************************************************************************************************************/

int lcd_init (void)
{
    return BOARD_OK;
}

uint16_t * lcd_back_buffer (void)
{
    return s_fb[s_back];
}

uint16_t * lcd_front_buffer (void)
{
    return s_fb[s_back ^ 1U];
}

void lcd_present (void)
{
    /* The swap happens at the next refresh boundary. */
    s_time_us = ((s_time_us / SIM_FRAME_US) + 1U) * SIM_FRAME_US;
    s_back   ^= 1U;
    s_presents++;
}

uint32_t lcd_vsync_count (void)
{
    return (uint32_t) (s_time_us / SIM_FRAME_US);
}

void lcd_wait_vsync (void)
{
    s_time_us = ((s_time_us / SIM_FRAME_US) + 1U) * SIM_FRAME_US;
}

void lcd_backlight (bool on)
{
    (void) on;
}

uint32_t lcd_dsi_error_count (void)
{
    return 0U;
}

int lcd_setup_result (void)
{
    return BOARD_OK;
}

/*******************************************************************************************************************
 * touch.h
 ******************************************************************************************************************/

static const touch_info_t s_touch_info =
{
    .present        = true,
    .i2c_addr       = 0x14U,
    .product_id     = "911",
    .firmware       = 0x1060U,
    .x_max          = LCD_WIDTH,
    .y_max          = LCD_HEIGHT,
    .config_version = 0x41U,
};

int touch_init (void)
{
    return BOARD_OK;
}

int touch_read (touch_point_t * points, int max_points)
{
    if (s_touch_down && (max_points > 0))
    {
        points[0].x = (int16_t) s_touch_x;
        points[0].y = (int16_t) s_touch_y;

        return 1;
    }

    return 0;
}

const touch_info_t * touch_info (void)
{
    return &s_touch_info;
}

/*******************************************************************************************************************
 * camera.h
 ******************************************************************************************************************/

/* Stores one pixel. Chroma is shared by a pair of pixels and is taken from the even one. */
static void put_ycbcr (int x, int y, int luma, int cb, int cr)
{
    uint8_t * pair = &s_frame[(y * CAMERA_WIDTH * 2) + ((x & ~1) * 2)];

    if (0 == (x & 1))
    {
        pair[0] = (uint8_t) cb;
        pair[1] = (uint8_t) luma;
        pair[2] = (uint8_t) cr;
    }
    else
    {
        pair[3] = (uint8_t) luma;
    }
}

static int clamp255 (int v)
{
    return (v < 0) ? 0 : ((v > 255) ? 255 : v);
}

static void render_frame (uint32_t index)
{
    for (int y = 0; y < CAMERA_HEIGHT; y++)
    {
        for (int x = 0; x < CAMERA_WIDTH; x++)
        {
            int luma = 128;
            int cb   = 128;
            int cr   = 128;

            if (s_camera_pattern)
            {
                const uint8_t * bar = s_ov3640_bar_ycbcr[x / 80];

                luma = bar[0];
                cb   = bar[1];
                cr   = bar[2];
            }
            else if (SIM_SCENE_MOTION == s_scene)
            {
                /* Diagonal gradient with a block texture, plus a disc that moves a few pixels per frame. */
                int cx = 120 + (int) ((index * 14U) % 400U);
                int cy = 240 + (int) (((index * 9U) % 200U)) - 100;
                int dx = x - cx;
                int dy = y - cy;

                luma = 40 + ((x + y) / 8) + ((((x / 32) + (y / 32)) & 1) * 24);
                cb   = 96 + (x / 10);
                cr   = 160 - (y / 6);
                if (((dx * dx) + (dy * dy)) < (60 * 60))
                {
                    luma = 235;
                    cb   = 110;
                    cr   = 150;
                }
            }
            else if ((SIM_SCENE_IMAGE == s_scene) && (NULL != s_image) && (x >= 80) && (x < 560))
            {
                int ix = ((x - 80) * s_image_size) / 480;
                int iy = (y * s_image_size) / 480;

                luma = s_image[(iy * s_image_size) + ix];
            }
            else
            {
                /* flat gray */
            }

            put_ycbcr(x, y, clamp255(luma), clamp255(cb), clamp255(cr));
        }
    }
}

int camera_init (void)
{
    (void) s_ov3640_fmt_yuv422;
    (void) s_ov3640_qxga;
    (void) s_ov3640_vga;
    (void) s_ov3640_test_pattern;

    s_camera_open = s_camera_present;

    return s_camera_present ? BOARD_OK : BOARD_ERR_NACK;
}

const uint8_t * camera_acquire (uint32_t timeout_ms)
{
    if (!s_camera_open)
    {
        return NULL;
    }

    uint64_t deadline = s_time_us + ((uint64_t) timeout_ms * 1000U);

    if (s_camera_next_us > deadline)
    {
        s_time_us = deadline;

        return NULL;
    }

    if (s_camera_next_us > s_time_us)
    {
        s_time_us = s_camera_next_us;
    }

    /* The next frame is the one whose exposure period contains "now". */
    s_camera_frames  = (uint32_t) (s_time_us / SIM_CAMERA_US) + 1U;
    s_camera_next_us = (uint64_t) s_camera_frames * SIM_CAMERA_US;
    render_frame(s_camera_frames);

    return s_frame;
}

void camera_release (void)
{
}

int camera_set_test_pattern (bool on)
{
    if (!s_camera_open)
    {
        return BOARD_ERR_STATE;
    }

    s_camera_pattern = on;

    return BOARD_OK;
}

void camera_get_stats (camera_stats_t * stats)
{
    memset(stats, 0, sizeof(*stats));
    stats->present      = s_camera_open;
    stats->chip_id      = s_camera_open ? 0x364CU : 0U;
    stats->frames       = s_camera_frames;
    stats->test_pattern = s_camera_pattern;
}

void camera_test_bar (int bar, uint8_t * y, uint8_t * cb, uint8_t * cr)
{
    int index = (bar < 0) ? 0 : ((bar > 7) ? 7 : bar);

    *y  = s_ov3640_bar_ycbcr[index][0];
    *cb = s_ov3640_bar_ycbcr[index][1];
    *cr = s_ov3640_bar_ycbcr[index][2];
}
