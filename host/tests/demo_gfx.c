/*
 * demo_gfx.c - renders a sample screen with every gfx and ui element into a PPM file
 */
#include <stdio.h>

#include "board/lcd.h"
#include "gfx/gfx.h"
#include "gfx/ui.h"
#include "sim.h"

int main (int argc, char ** argv)
{
    gfx_surface_t s;
    ui_input_t    in = {0};
    gfx_color_t   pal[256];
    static uint8_t ramp[256 * 24];

    sim_reset();
    gfx_surface_init(&s, lcd_back_buffer(), LCD_WIDTH, LCD_HEIGHT);
    gfx_fill(&s, GFX_BG);

    int y = ui_header(&s, "gfx sample", "EK-RA8D1");

    gfx_text(&s, 12, y + 10, &gfx_font_small, GFX_TEXT, "small 8x16  The quick brown fox jumps over 0123456789");
    gfx_text(&s, 12, y + 32, &gfx_font_medium, GFX_TEXT, "medium 12x24  AaBbCc 0123456789 !?");
    gfx_text(&s, 12, y + 62, &gfx_font_large, GFX_ACCENT, "large 16x32 {}[]()<>");
    gfx_text_scaled(&s, 12, y + 100, &gfx_font_large, 2, GFX_GOOD, "97.3 %");

    ui_rect_t panel = {12, 220, 456, 150};
    ui_panel(&s, &panel, "PANEL");
    int ly = 246;
    ly = ui_label_value(&s, 24, ly, 432, "capture", "15.0 fps", GFX_TEXT);
    ly = ui_label_value(&s, 24, ly, 432, "process", "3.21 ms", GFX_GOOD);
    ly = ui_label_value(&s, 24, ly, 432, "errors", "2", GFX_BAD);
    ui_rect_t bar = {24, (int16_t) (ly + 6), 432, 18};
    ui_bar(&s, &bar, 730, 1000, GFX_ACCENT);

    ui_input_update(&in, true, 300, 420);
    ui_rect_t b0 = {12, 390, 144, 56};
    ui_rect_t b1 = {168, 390, 144, 56};
    ui_rect_t b2 = {324, 390, 144, 56};
    (void) ui_button(&s, &in, &b0, "Active", true);
    (void) ui_button(&s, &in, &b1, "Pressed", false);
    (void) ui_button(&s, &in, &b2, "Long label text", false);

    for (int k = 0; k < 3; k++)
    {
        gfx_make_palette(pal, k);
        for (int j = 0; j < 24; j++)
        {
            for (int i = 0; i < 256; i++)
            {
                ramp[(j * 256) + i] = (uint8_t) i;
            }
        }

        gfx_blit_palette(&s, 112, 470 + (k * 32), ramp, 256, 24, 256, pal);
    }

    gfx_line(&s, 12, 580, 468, 640, GFX_WARN);
    gfx_line(&s, 12, 640, 468, 580, GFX_CYAN);
    gfx_rect(&s, 12, 580, 457, 61, GFX_PANEL_HI);
    gfx_fill_circle(&s, 240, 720, 40, GFX_MAGENTA);
    gfx_round_rect(&s, 320, 680, 140, 80, 20, GFX_GOOD);
    gfx_blit_gray_scaled(&s, 12, 680, ramp, 16, 4, 16, 12);

    /* drawing outside the surface must be harmless */
    gfx_fill_rect(&s, -50, 800, 100, 100, GFX_BAD);
    gfx_text(&s, 440, 830, &gfx_font_medium, GFX_TEXT, "clipped text");
    gfx_fill_circle(&s, 480, 854, 30, GFX_ACCENT);

    lcd_present();

    return sim_lcd_save_ppm((argc > 1) ? argv[1] : "demo_gfx.ppm");
}
