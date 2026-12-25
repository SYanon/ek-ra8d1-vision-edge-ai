/*
 * gfx.h - small software renderer for RGB565 frame buffers
 *
 * Everything is clipped to the surface, so callers may draw partly or fully
 * outside without harm. The code has no dependency on the board, which lets
 * the host tests render the same screens into image files.
 */
#ifndef GFX_GFX_H
#define GFX_GFX_H

#include <stdint.h>
#include "util/fmt.h"

typedef uint16_t gfx_color_t;

/* 8 bit per channel colour to RGB565. Usable in constant expressions. */
#define GFX_RGB(r, g, b)    ((gfx_color_t) ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xFF) >> 3)))

/* Palette shared by all applications (dark theme). */
#define GFX_BLACK           GFX_RGB(0, 0, 0)
#define GFX_WHITE           GFX_RGB(255, 255, 255)
#define GFX_BG              GFX_RGB(13, 17, 23)     /* screen background      */
#define GFX_PANEL           GFX_RGB(27, 34, 45)     /* cards and buttons      */
#define GFX_PANEL_HI        GFX_RGB(45, 56, 74)     /* borders, pressed state */
#define GFX_TEXT            GFX_RGB(230, 237, 243)
#define GFX_TEXT_DIM        GFX_RGB(139, 148, 158)
#define GFX_ACCENT          GFX_RGB(47, 129, 247)   /* blue                   */
#define GFX_GOOD            GFX_RGB(63, 185, 80)    /* green                  */
#define GFX_WARN            GFX_RGB(210, 153, 34)   /* amber                  */
#define GFX_BAD             GFX_RGB(248, 81, 73)    /* red                    */
#define GFX_CYAN            GFX_RGB(57, 197, 207)
#define GFX_MAGENTA         GFX_RGB(219, 97, 162)

typedef struct
{
    const uint8_t * bits;              /* glyph rows, most significant bit on the left */
    uint8_t         width;             /* cell size in pixels                          */
    uint8_t         height;
    uint8_t         row_bytes;         /* bytes per glyph row                          */
    uint8_t         first;             /* first character code in the table            */
    uint8_t         count;
} gfx_font_t;

extern const gfx_font_t gfx_font_small;  /*  8 x 16 */
extern const gfx_font_t gfx_font_medium; /* 12 x 24 */
extern const gfx_font_t gfx_font_large;  /* 16 x 32 */

typedef struct
{
    gfx_color_t * pixels;              /* row by row, no padding between rows */
    int           width;
    int           height;
} gfx_surface_t;

void gfx_surface_init(gfx_surface_t * s, gfx_color_t * pixels, int width, int height);

void gfx_fill(gfx_surface_t * s, gfx_color_t color);
void gfx_pixel(gfx_surface_t * s, int x, int y, gfx_color_t color);
void gfx_fill_rect(gfx_surface_t * s, int x, int y, int w, int h, gfx_color_t color);
void gfx_rect(gfx_surface_t * s, int x, int y, int w, int h, gfx_color_t color);
void gfx_round_rect(gfx_surface_t * s, int x, int y, int w, int h, int radius, gfx_color_t color);
void gfx_line(gfx_surface_t * s, int x0, int y0, int x1, int y1, gfx_color_t color);
void gfx_fill_circle(gfx_surface_t * s, int cx, int cy, int radius, gfx_color_t color);

/* Text. The functions return the x position after the last character. '\n' is not interpreted. */
int gfx_text(gfx_surface_t * s, int x, int y, const gfx_font_t * font, gfx_color_t color, const char * text);
int gfx_text_scaled(gfx_surface_t * s, int x, int y, const gfx_font_t * font, int scale, gfx_color_t color,
                    const char * text);
int gfx_text_width(const gfx_font_t * font, const char * text);
int gfx_text_centered(gfx_surface_t * s, int x, int y, int w, const gfx_font_t * font, gfx_color_t color,
                      const char * text);
int gfx_text_right(gfx_surface_t * s, int x_right, int y, const gfx_font_t * font, gfx_color_t color,
                   const char * text);
int gfx_printf(gfx_surface_t * s, int x, int y, const gfx_font_t * font, gfx_color_t color, const char * format,
               ...) FMT_PRINTF_LIKE(6, 7);

/* Images. "stride" is the distance between source rows in bytes (gray) or pixels (RGB565). */
void gfx_blit_gray(gfx_surface_t * s, int x, int y, const uint8_t * src, int w, int h, int stride);
void gfx_blit_gray_scaled(gfx_surface_t * s, int x, int y, const uint8_t * src, int w, int h, int stride,
                          int scale);
void gfx_blit_palette(gfx_surface_t * s, int x, int y, const uint8_t * src, int w, int h, int stride,
                      const gfx_color_t * palette);
void gfx_blit_rgb565(gfx_surface_t * s, int x, int y, const gfx_color_t * src, int w, int h, int stride);

gfx_color_t gfx_gray(uint8_t level);
gfx_color_t gfx_blend(gfx_color_t from, gfx_color_t to, int amount_0_to_256);

/* Fills a 256 entry palette: 0 = gray ramp, 1 = "heat" (black, red, yellow, white), 2 = "ocean" (dark blue to
 * cyan to white). */
void gfx_make_palette(gfx_color_t * palette, int kind);

#endif
