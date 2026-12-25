/*
 * gfx.c - small software renderer for RGB565 frame buffers, see gfx.h
 */
#include "gfx/gfx.h"

#include <stdarg.h>
#include <stddef.h>

void gfx_surface_init (gfx_surface_t * s, gfx_color_t * pixels, int width, int height)
{
    s->pixels = pixels;
    s->width  = width;
    s->height = height;
}

/* Clips a rectangle to the surface. Returns 0 if nothing is left. */
static int clip_rect (const gfx_surface_t * s, int * x, int * y, int * w, int * h)
{
    if (*x < 0)
    {
        *w += *x;
        *x  = 0;
    }

    if (*y < 0)
    {
        *h += *y;
        *y  = 0;
    }

    if ((*x + *w) > s->width)
    {
        *w = s->width - *x;
    }

    if ((*y + *h) > s->height)
    {
        *h = s->height - *y;
    }

    return (*w > 0) && (*h > 0);
}

void gfx_fill (gfx_surface_t * s, gfx_color_t color)
{
    gfx_fill_rect(s, 0, 0, s->width, s->height, color);
}

void gfx_pixel (gfx_surface_t * s, int x, int y, gfx_color_t color)
{
    if ((x >= 0) && (y >= 0) && (x < s->width) && (y < s->height))
    {
        s->pixels[(y * s->width) + x] = color;
    }
}

void gfx_fill_rect (gfx_surface_t * s, int x, int y, int w, int h, gfx_color_t color)
{
    if (!clip_rect(s, &x, &y, &w, &h))
    {
        return;
    }

    gfx_color_t * row = &s->pixels[(y * s->width) + x];

    for (int j = 0; j < h; j++)
    {
        for (int i = 0; i < w; i++)
        {
            row[i] = color;
        }

        row += s->width;
    }
}

void gfx_rect (gfx_surface_t * s, int x, int y, int w, int h, gfx_color_t color)
{
    gfx_fill_rect(s, x, y, w, 1, color);
    gfx_fill_rect(s, x, y + h - 1, w, 1, color);
    gfx_fill_rect(s, x, y, 1, h, color);
    gfx_fill_rect(s, x + w - 1, y, 1, h, color);
}

/* Half width of a quarter circle of the given radius at distance dy from its centre line
 * (integer square root by counting, the radii used are small). */
static int circle_span (int radius, int dy)
{
    int limit = (radius * radius) - (dy * dy);
    int dx    = 0;

    while (((dx + 1) * (dx + 1)) <= limit)
    {
        dx++;
    }

    return dx;
}

void gfx_round_rect (gfx_surface_t * s, int x, int y, int w, int h, int radius, gfx_color_t color)
{
    if ((radius * 2) > w)
    {
        radius = w / 2;
    }

    if ((radius * 2) > h)
    {
        radius = h / 2;
    }

    if (radius <= 0)
    {
        gfx_fill_rect(s, x, y, w, h, color);

        return;
    }

    /* Body between the rounded ends. */
    gfx_fill_rect(s, x, y + radius, w, h - (2 * radius), color);

    /* Rounded top and bottom, one scan line each. */
    for (int j = 0; j < radius; j++)
    {
        int inset = radius - circle_span(radius, radius - j);

        gfx_fill_rect(s, x + inset, y + j, w - (2 * inset), 1, color);
        gfx_fill_rect(s, x + inset, y + h - 1 - j, w - (2 * inset), 1, color);
    }
}

void gfx_fill_circle (gfx_surface_t * s, int cx, int cy, int radius, gfx_color_t color)
{
    for (int dy = -radius; dy <= radius; dy++)
    {
        int dx = circle_span(radius, (dy < 0) ? -dy : dy);

        gfx_fill_rect(s, cx - dx, cy + dy, (2 * dx) + 1, 1, color);
    }
}

void gfx_line (gfx_surface_t * s, int x0, int y0, int x1, int y1, gfx_color_t color)
{
    int dx  = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int dy  = (y1 > y0) ? (y1 - y0) : (y0 - y1);
    int sx  = (x0 < x1) ? 1 : -1;
    int sy  = (y0 < y1) ? 1 : -1;
    int err = dx - dy;

    /* Bresenham. The step count is bounded so that absurd coordinates cannot stall the caller. */
    for (int guard = dx + dy + 1; guard > 0; guard--)
    {
        gfx_pixel(s, x0, y0, color);
        if ((x0 == x1) && (y0 == y1))
        {
            break;
        }

        int e2 = 2 * err;
        if (e2 > -dy)
        {
            err -= dy;
            x0  += sx;
        }

        if (e2 < dx)
        {
            err += dx;
            y0  += sy;
        }
    }
}

/*******************************************************************************************************************
 * Text
 ******************************************************************************************************************/

static const uint8_t * glyph_bits (const gfx_font_t * font, char c)
{
    unsigned code = (unsigned char) c;

    if ((code < font->first) || (code >= ((unsigned) font->first + font->count)))
    {
        code = '?';
    }

    return &font->bits[(code - font->first) * (unsigned) font->height * font->row_bytes];
}

int gfx_text_scaled (gfx_surface_t * s, int x, int y, const gfx_font_t * font, int scale, gfx_color_t color,
                     const char * text)
{
    if (scale < 1)
    {
        scale = 1;
    }

    for ( ; '\0' != *text; text++)
    {
        const uint8_t * bits = glyph_bits(font, *text);

        /* Skip characters that are completely off screen. */
        if (((x + (font->width * scale)) > 0) && (x < s->width))
        {
            for (int row = 0; row < font->height; row++)
            {
                const uint8_t * p = &bits[row * font->row_bytes];

                for (int col = 0; col < font->width; col++)
                {
                    if (0 != (p[col >> 3] & (0x80 >> (col & 7))))
                    {
                        if (1 == scale)
                        {
                            gfx_pixel(s, x + col, y + row, color);
                        }
                        else
                        {
                            gfx_fill_rect(s, x + (col * scale), y + (row * scale), scale, scale, color);
                        }
                    }
                }
            }
        }

        x += font->width * scale;
    }

    return x;
}

int gfx_text (gfx_surface_t * s, int x, int y, const gfx_font_t * font, gfx_color_t color, const char * text)
{
    return gfx_text_scaled(s, x, y, font, 1, color, text);
}

int gfx_text_width (const gfx_font_t * font, const char * text)
{
    int count = 0;

    while ('\0' != text[count])
    {
        count++;
    }

    return count * font->width;
}

int gfx_text_centered (gfx_surface_t * s, int x, int y, int w, const gfx_font_t * font, gfx_color_t color,
                       const char * text)
{
    return gfx_text(s, x + ((w - gfx_text_width(font, text)) / 2), y, font, color, text);
}

int gfx_text_right (gfx_surface_t * s, int x_right, int y, const gfx_font_t * font, gfx_color_t color,
                    const char * text)
{
    return gfx_text(s, x_right - gfx_text_width(font, text), y, font, color, text);
}

int gfx_printf (gfx_surface_t * s, int x, int y, const gfx_font_t * font, gfx_color_t color, const char * format,
                ...)
{
    char    text[96];
    va_list ap;

    va_start(ap, format);
    (void) fmt_vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);

    return gfx_text(s, x, y, font, color, text);
}

/*******************************************************************************************************************
 * Images
 ******************************************************************************************************************/

gfx_color_t gfx_gray (uint8_t level)
{
    return (gfx_color_t) (((level & 0xF8U) << 8) | ((level & 0xFCU) << 3) | (level >> 3));
}

gfx_color_t gfx_blend (gfx_color_t from, gfx_color_t to, int amount_0_to_256)
{
    int a  = (amount_0_to_256 < 0) ? 0 : ((amount_0_to_256 > 256) ? 256 : amount_0_to_256);
    int r0 = (from >> 11) & 0x1F;
    int g0 = (from >> 5) & 0x3F;
    int b0 = from & 0x1F;
    int r1 = (to >> 11) & 0x1F;
    int g1 = (to >> 5) & 0x3F;
    int b1 = to & 0x1F;
    int r  = r0 + (((r1 - r0) * a) / 256);
    int g  = g0 + (((g1 - g0) * a) / 256);
    int b  = b0 + (((b1 - b0) * a) / 256);

    return (gfx_color_t) ((r << 11) | (g << 5) | b);
}

void gfx_make_palette (gfx_color_t * palette, int kind)
{
    for (int i = 0; i < 256; i++)
    {
        int r = i;
        int g = i;
        int b = i;

        if (1 == kind)
        {
            /* heat: black, red, yellow, white */
            r = (i < 96) ? ((i * 255) / 96) : 255;
            g = (i < 96) ? 0 : ((i < 192) ? (((i - 96) * 255) / 96) : 255);
            b = (i < 192) ? 0 : (((i - 192) * 255) / 63);
        }
        else if (2 == kind)
        {
            /* ocean: dark blue, cyan, white */
            r = (i < 160) ? 0 : (((i - 160) * 255) / 95);
            g = (i < 64) ? 0 : ((i < 160) ? (((i - 64) * 255) / 96) : 255);
            b = (i < 64) ? (64 + ((i * 191) / 64)) : 255;
        }
        else
        {
            /* gray ramp */
        }

        palette[i] = GFX_RGB(r, g, b);
    }
}

/* Clips a source rectangle that is drawn at (x, y). sx and sy receive the offset into the source. */
static int clip_blit (const gfx_surface_t * s, int * x, int * y, int * w, int * h, int * sx, int * sy)
{
    int x0 = *x;
    int y0 = *y;

    if (!clip_rect(s, x, y, w, h))
    {
        return 0;
    }

    *sx = *x - x0;
    *sy = *y - y0;

    return 1;
}

void gfx_blit_gray (gfx_surface_t * s, int x, int y, const uint8_t * src, int w, int h, int stride)
{
    int sx = 0;
    int sy = 0;

    if (!clip_blit(s, &x, &y, &w, &h, &sx, &sy))
    {
        return;
    }

    for (int j = 0; j < h; j++)
    {
        const uint8_t * in  = &src[((sy + j) * stride) + sx];
        gfx_color_t   * out = &s->pixels[((y + j) * s->width) + x];

        for (int i = 0; i < w; i++)
        {
            unsigned v = in[i];

            out[i] = (gfx_color_t) (((v & 0xF8U) << 8) | ((v & 0xFCU) << 3) | (v >> 3));
        }
    }
}

void gfx_blit_palette (gfx_surface_t * s, int x, int y, const uint8_t * src, int w, int h, int stride,
                       const gfx_color_t * palette)
{
    int sx = 0;
    int sy = 0;

    if (!clip_blit(s, &x, &y, &w, &h, &sx, &sy))
    {
        return;
    }

    for (int j = 0; j < h; j++)
    {
        const uint8_t * in  = &src[((sy + j) * stride) + sx];
        gfx_color_t   * out = &s->pixels[((y + j) * s->width) + x];

        for (int i = 0; i < w; i++)
        {
            out[i] = palette[in[i]];
        }
    }
}

void gfx_blit_rgb565 (gfx_surface_t * s, int x, int y, const gfx_color_t * src, int w, int h, int stride)
{
    int sx = 0;
    int sy = 0;

    if (!clip_blit(s, &x, &y, &w, &h, &sx, &sy))
    {
        return;
    }

    for (int j = 0; j < h; j++)
    {
        const gfx_color_t * in  = &src[((sy + j) * stride) + sx];
        gfx_color_t       * out = &s->pixels[((y + j) * s->width) + x];

        for (int i = 0; i < w; i++)
        {
            out[i] = in[i];
        }
    }
}

void gfx_blit_gray_scaled (gfx_surface_t * s, int x, int y, const uint8_t * src, int w, int h, int stride,
                           int scale)
{
    if (scale < 1)
    {
        scale = 1;
    }

    for (int j = 0; j < h; j++)
    {
        for (int i = 0; i < w; i++)
        {
            gfx_fill_rect(s, x + (i * scale), y + (j * scale), scale, scale, gfx_gray(src[(j * stride) + i]));
        }
    }
}
