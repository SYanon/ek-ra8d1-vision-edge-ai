/*
 * strokes.h - finger strokes and their conversion into a network input picture
 *
 * The network was trained on MNIST pictures: 28 x 28 pixels, the digit
 * scaled to fit a 20 x 20 box and placed so that its centre of mass sits in
 * the middle, with soft strokes two to three pixels wide. A drawing on the
 * touch panel is much larger and can sit anywhere, so it is not scaled as a
 * picture. The finger positions are kept as lines and drawn again at 28 x 28
 * with the right stroke width, size and position.
 */
#ifndef STROKES_H
#define STROKES_H

#include <stdbool.h>
#include <stdint.h>

#define STROKES_MAX_POINTS    (1500)
#define STROKES_IMAGE_SIZE    (28)

typedef struct
{
    int16_t x;                         /* a negative x marks "finger lifted" */
    int16_t y;
} stroke_point_t;

typedef struct
{
    stroke_point_t points[STROKES_MAX_POINTS];
    int            count;
    bool           pen_down;
} strokes_t;

void strokes_clear(strokes_t * s);

/* Finger at (x, y). Positions closer than two pixels to the previous one are dropped. */
void strokes_add(strokes_t * s, int x, int y);

/* Finger lifted: the next strokes_add() starts a new line. */
void strokes_lift(strokes_t * s);

/* Number of positions that are real points (not lift markers). */
int  strokes_points(const strokes_t * s);

/* Draws the strokes into a 28 x 28 gray picture (0 = paper, 255 = ink) in MNIST style.
 * Returns false and an empty picture if there is nothing to draw. */
bool strokes_render(const strokes_t * s, uint8_t * image);

#endif
