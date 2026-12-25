/*
 * convert.c - camera frame conversion, see convert.h
 *
 * The 4 to 3 reduction used by both preview functions:
 *
 *   source pixels   |  s0  |  s1  |  s2  |  s3  |
 *   output pixels   |   o0   |   o1   |   o2   |
 *
 *   o0 = (3 s0 +   s1) / 4
 *   o1 = (2 s1 + 2 s2) / 4
 *   o2 = (  s2 + 3 s3) / 4
 *
 * Each output pixel covers 4/3 source pixels, and the weights are the share
 * of each source pixel inside that span. The same rule is applied to rows.
 */
#include "vision/convert.h"

#define ROW_BYTES    (VIS_CAM_WIDTH * 2)

/* Vertical weights of the two source rows that feed output row (3n + k), in quarters. */
static const uint8_t s_weight_a[3] = {3U, 2U, 1U};
static const uint8_t s_weight_b[3] = {1U, 2U, 3U};

static inline int clamp_u8 (int v)
{
    return (v < 0) ? 0 : ((v > 255) ? 255 : v);
}

/* Full range BT.601 with 8 fractional bits:
 *   R = Y + 1.402 (Cr - 128)
 *   G = Y - 0.344 (Cb - 128) - 0.714 (Cr - 128)
 *   B = Y + 1.772 (Cb - 128) */
static inline uint16_t ycbcr_to_565 (int y, int cb, int cr)
{
    int u = cb - 128;
    int v = cr - 128;
    int r = clamp_u8(y + ((359 * v) >> 8));
    int g = clamp_u8(y - (((88 * u) + (183 * v)) >> 8));
    int b = clamp_u8(y + ((454 * u) >> 8));

    return (uint16_t) (((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

uint16_t vis_ycbcr_to_rgb565 (int y, int cb, int cr)
{
    return ycbcr_to_565(y, cb, cr);
}

void vis_yuv_to_rgb565_preview (const uint8_t * yuv, uint16_t * dst, int dst_stride, bool mirror)
{
    for (int row = 0; row < VIS_PREVIEW_HEIGHT; row++)
    {
        int             k   = row % 3;
        const uint8_t * a   = &yuv[(((row / 3) * 4) + k) * ROW_BYTES];
        const uint8_t * b   = a + ROW_BYTES;
        int             wa  = s_weight_a[k];
        int             wb  = s_weight_b[k];
        uint16_t      * out = &dst[row * dst_stride];
        int             pos  = mirror ? (VIS_PREVIEW_WIDTH - 1) : 0;
        int             step = mirror ? -1 : 1;

        /* One step handles 4 camera pixels (8 bytes: Cb0 Y0 Cr0 Y1 Cb1 Y2 Cr1 Y3) and writes 3 pixels. */
        for (int group = 0; group < (VIS_CAM_WIDTH / 4); group++)
        {
            /* Blend the two rows first. All values are scaled by 4. */
            int y0  = (wa * a[1]) + (wb * b[1]);
            int y1  = (wa * a[3]) + (wb * b[3]);
            int y2  = (wa * a[5]) + (wb * b[5]);
            int y3  = (wa * a[7]) + (wb * b[7]);
            int cb0 = (wa * a[0]) + (wb * b[0]);
            int cr0 = (wa * a[2]) + (wb * b[2]);
            int cb1 = (wa * a[4]) + (wb * b[4]);
            int cr1 = (wa * a[6]) + (wb * b[6]);

            /* Then the three output pixels. Luma is scaled by 16 here, chroma by 4 (8 for the middle one). */
            out[pos] = ycbcr_to_565(((3 * y0) + y1 + 8) >> 4, (cb0 + 2) >> 2, (cr0 + 2) >> 2);
            pos     += step;
            out[pos] = ycbcr_to_565(((2 * y1) + (2 * y2) + 8) >> 4, (cb0 + cb1 + 4) >> 3, (cr0 + cr1 + 4) >> 3);
            pos     += step;
            out[pos] = ycbcr_to_565((y2 + (3 * y3) + 8) >> 4, (cb1 + 2) >> 2, (cr1 + 2) >> 2);
            pos     += step;

            a += 8;
            b += 8;
        }
    }
}

void vis_yuv_to_gray_preview (const uint8_t * yuv, uint8_t * dst, bool mirror)
{
    for (int row = 0; row < VIS_PREVIEW_HEIGHT; row++)
    {
        int             k   = row % 3;
        const uint8_t * a   = &yuv[(((row / 3) * 4) + k) * ROW_BYTES];
        const uint8_t * b   = a + ROW_BYTES;
        int             wa  = s_weight_a[k];
        int             wb  = s_weight_b[k];
        uint8_t       * out = &dst[row * VIS_PREVIEW_WIDTH];
        int             pos  = mirror ? (VIS_PREVIEW_WIDTH - 1) : 0;
        int             step = mirror ? -1 : 1;

        for (int group = 0; group < (VIS_CAM_WIDTH / 4); group++)
        {
            int y0 = (wa * a[1]) + (wb * b[1]);
            int y1 = (wa * a[3]) + (wb * b[3]);
            int y2 = (wa * a[5]) + (wb * b[5]);
            int y3 = (wa * a[7]) + (wb * b[7]);

            out[pos] = (uint8_t) (((3 * y0) + y1 + 8) >> 4);
            pos     += step;
            out[pos] = (uint8_t) (((2 * y1) + (2 * y2) + 8) >> 4);
            pos     += step;
            out[pos] = (uint8_t) ((y2 + (3 * y3) + 8) >> 4);
            pos     += step;

            a += 8;
            b += 8;
        }
    }
}

void vis_yuv_to_gray_blocks (const uint8_t * yuv, int x0, int y0, int block, uint8_t * dst, int out_w, int out_h)
{
    int area = block * block;

    for (int oy = 0; oy < out_h; oy++)
    {
        for (int ox = 0; ox < out_w; ox++)
        {
            /* Luma of camera pixel (x, y) is the byte at offset 2x + 1 of row y. */
            const uint8_t * p   = &yuv[((y0 + (oy * block)) * ROW_BYTES) + ((x0 + (ox * block)) * 2) + 1];
            int             sum = 0;

            for (int j = 0; j < block; j++)
            {
                for (int i = 0; i < block; i++)
                {
                    sum += p[i * 2];
                }

                p += ROW_BYTES;
            }

            dst[(oy * out_w) + ox] = (uint8_t) ((sum + (area / 2)) / area);
        }
    }
}
