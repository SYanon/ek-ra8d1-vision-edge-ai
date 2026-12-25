/*
 * appkit.c - shared start-up and frame loop, see appkit.h
 */
#include "appkit/appkit.h"

#include <stddef.h>

#include "board/board.h"
#include "board/camera.h"
#include "board/console.h"
#include "board/lcd.h"
#include "util/fmt.h"
#include "util/stats.h"

static bool         s_touch_ok;
static rate_meter_t s_fps;

uint32_t appkit_start (const char * app_name, uint32_t devices)
{
    uint32_t working = 0U;

    console_printf("\n==== EK-RA8D1 %s ====\n", app_name);
    console_printf("FSP %s, CPU %u MHz, built %s %s\n", board_fsp_version(), (unsigned) (board_cpu_hz() / 1000000U),
                   __DATE__, __TIME__);

    int err = lcd_init();
    if (BOARD_OK != err)
    {
        console_printf("Display: %s (FSP error %d). Is the LCD board on J58?\n", board_error_text(err),
                       board_driver_error());
        board_fatal("display start-up failed", err);
    }

    if (BOARD_OK != lcd_setup_result())
    {
        console_printf("Display: a panel set-up command was not confirmed (%s). The picture may still be right.\n",
                       board_error_text(lcd_setup_result()));
    }

    if (0U != (devices & APPKIT_TOUCH))
    {
        err = touch_init();
        if (BOARD_OK == err)
        {
            s_touch_ok = true;
            working   |= APPKIT_TOUCH;
        }
        else
        {
            console_printf("Touch: %s. The buttons S1 and S2 still work.\n", board_error_text(err));
        }
    }

    if (0U != (devices & APPKIT_CAMERA))
    {
        err = camera_init();
        if (BOARD_OK == err)
        {
            working |= APPKIT_CAMERA;
        }
        else
        {
            console_printf("Camera: %s. Is the camera board on J59 and SW1-3 ON?\n", board_error_text(err));
        }
    }

    return working;
}

void appkit_touch_ready (bool ready)
{
    s_touch_ok = ready;
}

void appkit_begin (appkit_frame_t * f)
{
    gfx_surface_init(&f->screen, lcd_back_buffer(), LCD_WIDTH, LCD_HEIGHT);

    f->now_ms      = board_millis();
    f->point_count = 0;

    if (s_touch_ok)
    {
        int count = touch_read(f->points, TOUCH_MAX_POINTS);

        f->point_count = (count > 0) ? count : 0;
    }

    ui_input_update(&f->touch, f->point_count > 0, f->points[0].x, f->points[0].y);
}

void appkit_end (appkit_frame_t * f)
{
    lcd_present();

    f->frame_number++;
    rate_meter_event(&s_fps, board_millis());
    f->fps_x10 = s_fps.per_second_x10;
}

int appkit_header (appkit_frame_t * f, const char * title)
{
    char text[24];

    (void) fmt_snprintf(text, sizeof(text), "%u.%u fps", (unsigned) (f->fps_x10 / 10U),
                        (unsigned) (f->fps_x10 % 10U));

    return ui_header(&f->screen, title, text);
}

void appkit_message (appkit_frame_t * f, int y, const char * title, const char * const * lines, int count,
                     gfx_color_t color)
{
    gfx_surface_t * s = &f->screen;
    int             h = 56 + (count * 22);

    ui_panel(s, &UI_RECT(16, y, s->width - 32, h), NULL);
    gfx_fill_rect(s, 16, y, 6, h, color);
    gfx_text(s, 34, y + 12, &gfx_font_medium, color, title);

    for (int i = 0; i < count; i++)
    {
        gfx_text(s, 34, y + 46 + (i * 22), &gfx_font_small, GFX_TEXT, lines[i]);
    }
}

void appkit_camera_missing (appkit_frame_t * f, int y)
{
    static const char * const lines[] =
    {
        "The OV3640 sensor did not answer on the I2C bus.",
        "1. Camera board plugged into J59, lens facing up?",
        "2. Switch SW1-3 (CAMERA) ON, SW1-7 (SDRAM) ON,",
        "   all other SW1 switches OFF.",
        "3. Press the reset button S3 after a change.",
        "The serial console shows the exact error."
    };

    appkit_message(f, y, "CAMERA NOT FOUND", lines, 6, GFX_BAD);
}
