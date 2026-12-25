/*
 * strokes.c - see strokes.h
 */
#include "strokes.h"

#include <string.h>

#define N           (STROKES_IMAGE_SIZE)
#define BOX         (18.0f)            /* the finger path is fitted into 18 pixels. With the stroke width the */
                                       /* ink then covers about 20, like in MNIST                              */
#define MIN_EXTENT  (24.0f)            /* a dot or tiny scribble is not blown up to full size                  */
#define CORE        (0.6f)             /* distance from the line up to which the ink is full                   */
#define EDGE        (1.6f)             /* distance at which the ink has faded to nothing                       */

void strokes_clear (strokes_t * s)
{
    s->count    = 0;
    s->pen_down = false;
}

void strokes_add (strokes_t * s, int x, int y)
{
    if (s->count >= STROKES_MAX_POINTS)
    {
        return;
    }

    if (s->pen_down && (s->count > 0))
    {
        int dx = x - s->points[s->count - 1].x;
        int dy = y - s->points[s->count - 1].y;

        if (((dx * dx) + (dy * dy)) < 4)
        {
            return;
        }
    }

    s->points[s->count].x = (int16_t) x;
    s->points[s->count].y = (int16_t) y;
    s->count++;
    s->pen_down = true;
}

void strokes_lift (strokes_t * s)
{
    if (s->pen_down && (s->count < STROKES_MAX_POINTS))
    {
        s->points[s->count].x = -1;
        s->points[s->count].y = -1;
        s->count++;
    }

    s->pen_down = false;
}

int strokes_points (const strokes_t * s)
{
    int points = 0;

    for (int i = 0; i < s->count; i++)
    {
        points += (s->points[i].x >= 0) ? 1 : 0;
    }

    return points;
}

/* Ink of one line segment from (ax, ay) to (bx, by), in picture coordinates. Every pixel near the segment
 * gets a value that depends on its distance to the segment: full inside CORE, fading out toward EDGE. The
 * fade is linear in the squared distance, which needs no square root. */
static void draw_segment (uint8_t * image, float ax, float ay, float bx, float by)
{
    float min_x = ((ax < bx) ? ax : bx) - EDGE;
    float max_x = ((ax > bx) ? ax : bx) + EDGE;
    float min_y = ((ay < by) ? ay : by) - EDGE;
    float max_y = ((ay > by) ? ay : by) + EDGE;
    int   x0    = (min_x < 0.0f) ? 0 : (int) min_x;
    int   y0    = (min_y < 0.0f) ? 0 : (int) min_y;
    int   x1    = (max_x > (float) (N - 1)) ? (N - 1) : (int) max_x;
    int   y1    = (max_y > (float) (N - 1)) ? (N - 1) : (int) max_y;
    float dx    = bx - ax;
    float dy    = by - ay;
    float len2  = (dx * dx) + (dy * dy);

    for (int y = y0; y <= y1; y++)
    {
        for (int x = x0; x <= x1; x++)
        {
            /* Pixel centre, and the nearest point on the segment. */
            float px = (float) x + 0.5f;
            float py = (float) y + 0.5f;
            float t  = 0.0f;

            if (len2 > 0.0001f)
            {
                t = (((px - ax) * dx) + ((py - ay) * dy)) / len2;
                t = (t < 0.0f) ? 0.0f : ((t > 1.0f) ? 1.0f : t);
            }

            float ex = px - (ax + (t * dx));
            float ey = py - (ay + (t * dy));
            float d2 = (ex * ex) + (ey * ey);
            float v  = ((EDGE * EDGE) - d2) / ((EDGE * EDGE) - (CORE * CORE));

            if (v > 0.0f)
            {
                uint8_t ink = (v >= 1.0f) ? 255U : (uint8_t) (v * 255.0f);

                if (ink > image[(y * N) + x])
                {
                    image[(y * N) + x] = ink;
                }
            }
        }
    }
}

/* Draws all strokes with picture = canvas * scale + offset. */
static void draw_all (const strokes_t * s, float scale, float off_x, float off_y, uint8_t * image)
{
    memset(image, 0, N * N);

    for (int i = 0; i < s->count; i++)
    {
        if (s->points[i].x < 0)
        {
            continue;
        }

        /* A segment runs from this point to the next one of the same stroke. A stroke that is a single
         * point is drawn as a dot (segment of length zero). */
        bool  has_next = ((i + 1) < s->count) && (s->points[i + 1].x >= 0);
        bool  has_prev = (i > 0) && (s->points[i - 1].x >= 0);
        float ax       = ((float) s->points[i].x * scale) + off_x;
        float ay       = ((float) s->points[i].y * scale) + off_y;

        if (has_next)
        {
            draw_segment(image, ax, ay, ((float) s->points[i + 1].x * scale) + off_x,
                         ((float) s->points[i + 1].y * scale) + off_y);
        }
        else if (!has_prev)
        {
            draw_segment(image, ax, ay, ax, ay);
        }
        else
        {
            /* last point of a stroke: already covered by the segment that ends here */
        }
    }
}

bool strokes_render (const strokes_t * s, uint8_t * image)
{
    int min_x = 32767;
    int min_y = 32767;
    int max_x = -1;
    int max_y = -1;

    for (int i = 0; i < s->count; i++)
    {
        if (s->points[i].x >= 0)
        {
            min_x = (s->points[i].x < min_x) ? s->points[i].x : min_x;
            max_x = (s->points[i].x > max_x) ? s->points[i].x : max_x;
            min_y = (s->points[i].y < min_y) ? s->points[i].y : min_y;
            max_y = (s->points[i].y > max_y) ? s->points[i].y : max_y;
        }
    }

    if (max_x < 0)
    {
        memset(image, 0, N * N);

        return false;
    }

    /* Step 1: scale so that the larger side of the bounding box becomes BOX pixels, centre the box. */
    float extent = (float) (((max_x - min_x) > (max_y - min_y)) ? (max_x - min_x) : (max_y - min_y));

    if (extent < MIN_EXTENT)
    {
        extent = MIN_EXTENT;
    }

    float scale = BOX / extent;
    float off_x = ((float) N * 0.5f) - (((float) (min_x + max_x) * 0.5f) * scale);
    float off_y = ((float) N * 0.5f) - (((float) (min_y + max_y) * 0.5f) * scale);

    draw_all(s, scale, off_x, off_y, image);

    /* Step 2: find the centre of mass of the ink and draw again, shifted so that it lands in the middle.
     * MNIST pictures are centred this way, and the network has never seen anything else. */
    float mass = 0.0f;
    float sum_x = 0.0f;
    float sum_y = 0.0f;

    for (int y = 0; y < N; y++)
    {
        for (int x = 0; x < N; x++)
        {
            float v = (float) image[(y * N) + x];

            mass  += v;
            sum_x += v * ((float) x + 0.5f);
            sum_y += v * ((float) y + 0.5f);
        }
    }

    if (mass > 0.0f)
    {
        off_x += ((float) N * 0.5f) - (sum_x / mass);
        off_y += ((float) N * 0.5f) - (sum_y / mass);
        draw_all(s, scale, off_x, off_y, image);
    }

    return true;
}
