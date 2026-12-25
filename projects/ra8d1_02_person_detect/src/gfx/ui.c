/*
 * ui.c - touch widgets, see ui.h
 */
#include "gfx/ui.h"

#define UI_HEADER_HEIGHT    (40)
#define UI_RADIUS           (8)

void ui_input_update (ui_input_t * in, bool touching, int x, int y)
{
    in->pressed  = touching && !in->down;
    in->released = !touching && in->down;
    in->down     = touching;

    if (touching)
    {
        in->x = (int16_t) x;
        in->y = (int16_t) y;
    }
}

bool ui_hit (const ui_input_t * in, const ui_rect_t * r)
{
    return (in->x >= r->x) && (in->x < (r->x + r->w)) && (in->y >= r->y) && (in->y < (r->y + r->h));
}

int ui_header (gfx_surface_t * s, const char * title, const char * right_text)
{
    gfx_fill_rect(s, 0, 0, s->width, UI_HEADER_HEIGHT, GFX_PANEL);
    gfx_fill_rect(s, 0, UI_HEADER_HEIGHT - 2, s->width, 2, GFX_ACCENT);
    gfx_text(s, 12, 7, &gfx_font_medium, GFX_TEXT, title);

    if (0 != right_text)
    {
        gfx_text_right(s, s->width - 12, 12, &gfx_font_small, GFX_TEXT_DIM, right_text);
    }

    return UI_HEADER_HEIGHT;
}

bool ui_button (gfx_surface_t * s, const ui_input_t * in, const ui_rect_t * r, const char * label, bool active)
{
    bool        inside = ui_hit(in, r);
    bool        held   = in->down && inside;
    gfx_color_t face   = active ? GFX_ACCENT : (held ? GFX_PANEL_HI : GFX_PANEL);
    gfx_color_t text   = active ? GFX_WHITE : GFX_TEXT;

    gfx_round_rect(s, r->x, r->y, r->w, r->h, UI_RADIUS, active ? GFX_ACCENT : GFX_PANEL_HI);
    gfx_round_rect(s, r->x + 1, r->y + 1, r->w - 2, r->h - 2, UI_RADIUS - 1, face);

    /* Use the medium font when the label fits, otherwise the small one. */
    const gfx_font_t * font = &gfx_font_medium;
    if ((gfx_text_width(font, label) > (r->w - 8)) || (r->h < 30))
    {
        font = &gfx_font_small;
    }

    gfx_text_centered(s, r->x, r->y + ((r->h - font->height) / 2), r->w, font, text, label);

    return in->pressed && inside;
}

void ui_panel (gfx_surface_t * s, const ui_rect_t * r, const char * caption)
{
    gfx_round_rect(s, r->x, r->y, r->w, r->h, UI_RADIUS, GFX_PANEL);

    if (0 != caption)
    {
        gfx_text(s, r->x + 10, r->y + 6, &gfx_font_small, GFX_TEXT_DIM, caption);
    }
}

void ui_bar (gfx_surface_t * s, const ui_rect_t * r, int value, int full_scale, gfx_color_t color)
{
    int filled = 0;

    if (full_scale > 0)
    {
        int clamped = (value < 0) ? 0 : ((value > full_scale) ? full_scale : value);

        filled = (int) (((long) clamped * r->w) / full_scale);
    }

    gfx_fill_rect(s, r->x, r->y, r->w, r->h, GFX_BG);
    gfx_fill_rect(s, r->x, r->y, filled, r->h, color);
    gfx_rect(s, r->x, r->y, r->w, r->h, GFX_PANEL_HI);
}

int ui_label_value (gfx_surface_t * s, int x, int y, int w, const char * label, const char * value,
                    gfx_color_t value_color)
{
    gfx_text(s, x, y, &gfx_font_small, GFX_TEXT_DIM, label);
    gfx_text_right(s, x + w, y, &gfx_font_small, value_color, value);

    return y + gfx_font_small.height + 4;
}

int ui_tabs (gfx_surface_t * s, const ui_input_t * in, int y, int h, const char * const * labels, int count,
             int current)
{
    int w = s->width / count;

    for (int i = 0; i < count; i++)
    {
        if (ui_button(s, in, &UI_RECT((i * w) + 2, y, w - 4, h), labels[i], i == current))
        {
            current = i;
        }
    }

    return current;
}
