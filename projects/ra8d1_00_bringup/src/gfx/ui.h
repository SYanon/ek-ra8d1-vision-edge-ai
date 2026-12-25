/*
 * ui.h - a handful of touch widgets drawn with gfx
 *
 * The style is "immediate mode": every frame the application calls the widget
 * functions again. Each call draws the widget and tells whether it was used.
 * There is no widget tree and no stored layout, which keeps the applications
 * short and easy to follow.
 */
#ifndef GFX_UI_H
#define GFX_UI_H

#include <stdbool.h>
#include "gfx/gfx.h"

typedef struct
{
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
} ui_rect_t;

/* Touch state for one frame. Fill it with ui_input_update(). */
typedef struct
{
    bool    down;                      /* a finger is on the screen             */
    bool    pressed;                   /* it came down in this frame            */
    bool    released;                  /* it was lifted in this frame           */
    int16_t x;                         /* last known position                   */
    int16_t y;
} ui_input_t;

/* A rectangle as a value, for example ui_button(s, in, &UI_RECT(10, 20, 100, 40), "OK", false). */
#define UI_RECT(x, y, w, h)    ((ui_rect_t) {(int16_t) (x), (int16_t) (y), (int16_t) (w), (int16_t) (h)})

void ui_input_update(ui_input_t * in, bool touching, int x, int y);
bool ui_hit(const ui_input_t * in, const ui_rect_t * r);

/* Title bar across the top of the screen. Returns its height. */
int ui_header(gfx_surface_t * s, const char * title, const char * right_text);

/* Push button. "active" draws it highlighted (for toggles and selected tabs). Returns true in the frame the
 * finger comes down on it. */
bool ui_button(gfx_surface_t * s, const ui_input_t * in, const ui_rect_t * r, const char * label, bool active);

/* Card background with an optional caption in the top left corner. */
void ui_panel(gfx_surface_t * s, const ui_rect_t * r, const char * caption);

/* Horizontal bar, value and full_scale in the same unit. */
void ui_bar(gfx_surface_t * s, const ui_rect_t * r, int value, int full_scale, gfx_color_t color);

/* "label      value" line. Returns the y position for the next line. */
/* A row of equally wide buttons across the surface, one of them selected. Returns the selected index, which
 * changes in the frame a finger comes down on another tab. */
int ui_tabs(gfx_surface_t * s, const ui_input_t * in, int y, int h, const char * const * labels, int count,
            int current);

int ui_label_value(gfx_surface_t * s, int x, int y, int w, const char * label, const char * value,
                   gfx_color_t value_color);

#endif
