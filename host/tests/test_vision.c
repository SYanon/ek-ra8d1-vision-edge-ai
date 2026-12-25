/*
 * test_vision.c - conversion and filter kernels
 *
 * The file is compiled with -DHOST_MVE_EMULATION, so the *_helium functions
 * run the real kernel source on the C models of the intrinsics.
 */
#include <math.h>
#include <stdlib.h>

#include "test.h"
#include "vision/convert.h"
#include "vision/filters.h"

static uint8_t  s_yuv[VIS_CAM_WIDTH * VIS_CAM_HEIGHT * 2];
static uint16_t s_rgb[VIS_PREVIEW_WIDTH * VIS_PREVIEW_HEIGHT];
static uint8_t  s_gray[VIS_PREVIEW_WIDTH * VIS_PREVIEW_HEIGHT];
static uint8_t  s_gray2[VIS_PREVIEW_WIDTH * VIS_PREVIEW_HEIGHT];

static uint32_t s_seed = 1U;

static uint32_t rnd (void)
{
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 17;
    s_seed ^= s_seed << 5;

    return s_seed;
}

static void set_pixel (int x, int y, int luma, int cb, int cr)
{
    uint8_t * pair = &s_yuv[(y * VIS_CAM_WIDTH * 2) + ((x & ~1) * 2)];

    pair[(0 == (x & 1)) ? 1 : 3] = (uint8_t) luma;
    if (0 == (x & 1))
    {
        pair[0] = (uint8_t) cb;
        pair[2] = (uint8_t) cr;
    }
}

static int luma_at (int x, int y)
{
    return s_yuv[(y * VIS_CAM_WIDTH * 2) + (x * 2) + 1];
}

/* Slow, obviously correct model of the 4 to 3 area reduction: output pixel (ox, oy) covers the camera
 * rectangle [ox * 4/3, (ox + 1) * 4/3) x [oy * 4/3, (oy + 1) * 4/3). Integrate luma over it in units of 1/3. */
static double preview_luma_reference (int ox, int oy)
{
    double sum = 0.0;

    for (int sy = oy * 4; sy < ((oy + 1) * 4); sy++)
    {
        for (int sx = ox * 4; sx < ((ox + 1) * 4); sx++)
        {
            sum += luma_at(sx / 3, sy / 3);
        }
    }

    return sum / 16.0;
}

static void test_convert (void)
{
    /* Uniform colours must come out exactly. */
    static const int colours[5][3] = {{0, 128, 128}, {255, 128, 128}, {76, 85, 255}, {150, 44, 21}, {29, 255, 107}};

    for (int c = 0; c < 5; c++)
    {
        for (int y = 0; y < VIS_CAM_HEIGHT; y++)
        {
            for (int x = 0; x < VIS_CAM_WIDTH; x++)
            {
                set_pixel(x, y, colours[c][0], colours[c][1], colours[c][2]);
            }
        }

        vis_yuv_to_rgb565_preview(s_yuv, s_rgb, VIS_PREVIEW_WIDTH, false);

        uint16_t expect = vis_ycbcr_to_rgb565(colours[c][0], colours[c][1], colours[c][2]);
        int      wrong  = 0;
        for (int i = 0; i < (VIS_PREVIEW_WIDTH * VIS_PREVIEW_HEIGHT); i++)
        {
            wrong += (s_rgb[i] != expect);
        }

        CHECK_INT(wrong, 0);
    }

    /* Known colour values: black, white, and the three primaries (BT.601 full range). */
    CHECK_INT(vis_ycbcr_to_rgb565(0, 128, 128), 0x0000);
    CHECK_INT(vis_ycbcr_to_rgb565(255, 128, 128), 0xFFFF);
    CHECK_INT(vis_ycbcr_to_rgb565(76, 85, 255) & 0xF800, 0xF800);   /* red   */
    CHECK_INT(vis_ycbcr_to_rgb565(150, 44, 21) & 0x07E0, 0x07E0);   /* green */
    CHECK_INT(vis_ycbcr_to_rgb565(29, 255, 107) & 0x001F, 0x001F);  /* blue  */
    CHECK((vis_ycbcr_to_rgb565(76, 85, 255) & 0x07FF) < 0x0100);

    /* Random image: gray preview against the reference model, within rounding. */
    for (int y = 0; y < VIS_CAM_HEIGHT; y++)
    {
        for (int x = 0; x < VIS_CAM_WIDTH; x++)
        {
            set_pixel(x, y, (int) (rnd() & 0xFFU), (int) (rnd() & 0xFFU), (int) (rnd() & 0xFFU));
        }
    }

    vis_yuv_to_gray_preview(s_yuv, s_gray, false);

    double worst = 0.0;
    for (int oy = 0; oy < VIS_PREVIEW_HEIGHT; oy++)
    {
        for (int ox = 0; ox < VIS_PREVIEW_WIDTH; ox++)
        {
            double err = fabs(preview_luma_reference(ox, oy) - (double) s_gray[(oy * VIS_PREVIEW_WIDTH) + ox]);
            if (err > worst)
            {
                worst = err;
            }
        }
    }

    CHECK(worst <= 0.51);

    /* Mirror: same image, rows reversed. */
    vis_yuv_to_gray_preview(s_yuv, s_gray2, true);
    int mirror_wrong = 0;
    for (int oy = 0; oy < VIS_PREVIEW_HEIGHT; oy++)
    {
        for (int ox = 0; ox < VIS_PREVIEW_WIDTH; ox++)
        {
            mirror_wrong += (s_gray2[(oy * VIS_PREVIEW_WIDTH) + ox] !=
                             s_gray[(oy * VIS_PREVIEW_WIDTH) + (VIS_PREVIEW_WIDTH - 1 - ox)]);
        }
    }

    CHECK_INT(mirror_wrong, 0);

    /* The colour preview carries the same luma: with neutral chroma its green channel is the gray value. */
    for (int y = 0; y < VIS_CAM_HEIGHT; y++)
    {
        for (int x = 0; x < VIS_CAM_WIDTH; x += 2)
        {
            s_yuv[(y * VIS_CAM_WIDTH * 2) + (x * 2)]     = 128U;
            s_yuv[(y * VIS_CAM_WIDTH * 2) + (x * 2) + 2] = 128U;
        }
    }

    vis_yuv_to_rgb565_preview(s_yuv, s_rgb, VIS_PREVIEW_WIDTH, false);
    vis_yuv_to_gray_preview(s_yuv, s_gray, false);
    int luma_wrong = 0;
    for (int i = 0; i < (VIS_PREVIEW_WIDTH * VIS_PREVIEW_HEIGHT); i++)
    {
        luma_wrong += (((s_rgb[i] >> 5) & 0x3F) != (s_gray[i] >> 2));
    }

    CHECK_INT(luma_wrong, 0);

    /* Block average: 480 x 480 centre square to 96 x 96. */
    static uint8_t small[96 * 96];
    vis_yuv_to_gray_blocks(s_yuv, 80, 0, 5, small, 96, 96);
    int block_wrong = 0;
    for (int oy = 0; oy < 96; oy++)
    {
        for (int ox = 0; ox < 96; ox++)
        {
            int sum = 0;
            for (int j = 0; j < 5; j++)
            {
                for (int i = 0; i < 5; i++)
                {
                    sum += luma_at(80 + (ox * 5) + i, (oy * 5) + j);
                }
            }

            block_wrong += (small[(oy * 96) + ox] != (uint8_t) ((sum + 12) / 25));
        }
    }

    CHECK_INT(block_wrong, 0);
}

static void test_filters (void)
{
    enum { W = 61, H = 23, N = W * H };
    static uint8_t a[N + 32];
    static uint8_t b[N + 32];
    static uint8_t out_s[N + 32];
    static uint8_t out_h[N + 32];

    CHECK(vis_helium_built());

    /* Helium must not be selectable before the self-test has run. */
    CHECK_INT(vis_set_impl(VIS_IMPL_HELIUM), VIS_IMPL_SCALAR);
    CHECK_INT(vis_selftest(), 0);
    CHECK_INT(vis_set_impl(VIS_IMPL_HELIUM), VIS_IMPL_HELIUM);

    for (int round = 0; round < 50; round++)
    {
        for (int i = 0; i < (N + 32); i++)
        {
            a[i] = (uint8_t) rnd();
            b[i] = (uint8_t) rnd();
        }

        uint32_t n     = rnd() % (N + 1);
        uint8_t  level = (uint8_t) rnd();

        memset(out_s, 0x5A, sizeof(out_s));
        memset(out_h, 0x5A, sizeof(out_h));
        vis_absdiff_scalar(a, b, out_s, n);
        vis_absdiff_helium(a, b, out_h, n);
        CHECK(0 == memcmp(out_s, out_h, sizeof(out_s)));

        vis_threshold_scalar(a, out_s, n, level);
        vis_threshold_helium(a, out_h, n, level);
        CHECK(0 == memcmp(out_s, out_h, sizeof(out_s)));

        CHECK_INT(vis_sum_helium(a, n), vis_sum_scalar(a, n));
        CHECK_INT(vis_count_above_helium(a, n, level), vis_count_above_scalar(a, n, level));

        int w = 3 + (int) (rnd() % (W - 2));
        memset(out_s, 0x5A, sizeof(out_s));
        memset(out_h, 0x5A, sizeof(out_h));
        vis_sobel_scalar(a, out_s, w, H);
        vis_sobel_helium(a, out_h, w, H);
        CHECK(0 == memcmp(out_s, out_h, sizeof(out_s)));
    }

    /* Spot values of the scalar reference itself. */
    {
        const uint8_t p[4] = {10, 200, 0, 255};
        const uint8_t q[4] = {30, 50, 0, 0};
        uint8_t       d[4];

        vis_absdiff_scalar(p, q, d, 4);
        CHECK_INT(d[0], 20);
        CHECK_INT(d[1], 150);
        CHECK_INT(d[2], 0);
        CHECK_INT(d[3], 255);

        vis_threshold_scalar(p, d, 4, 10);
        CHECK_INT(d[0], 0);
        CHECK_INT(d[1], 255);
        CHECK_INT(vis_sum_scalar(p, 4), 465);
        CHECK_INT(vis_count_above_scalar(p, 4, 199), 2);
    }

    /* Sobel on a vertical step edge: strong response on the edge columns, zero in flat areas and borders. */
    {
        enum { SW = 16, SH = 8 };
        uint8_t img[SW * SH];
        uint8_t edge[SW * SH];

        for (int y = 0; y < SH; y++)
        {
            for (int x = 0; x < SW; x++)
            {
                img[(y * SW) + x] = (x < 8) ? 10U : 50U;
            }
        }

        vis_sobel_scalar(img, edge, SW, SH);
        CHECK_INT(edge[(3 * SW) + 3], 0);
        CHECK_INT(edge[(3 * SW) + 7], 160);        /* 4 * (50 - 10) */
        CHECK_INT(edge[(3 * SW) + 8], 160);
        CHECK_INT(edge[(3 * SW) + 12], 0);
        CHECK_INT(edge[7], 0);                     /* border */
        CHECK_INT(edge[(3 * SW) + 15], 0);         /* border */
    }

    /* Histogram, equalisation and Otsu. */
    {
        static uint8_t  img[1000];
        static uint8_t  eq[1000];
        static uint32_t hist[256];
        static uint8_t  lut[256];

        for (int i = 0; i < 1000; i++)
        {
            img[i] = (uint8_t) ((i < 600) ? (40 + (i % 5)) : (200 + (i % 7)));
        }

        vis_histogram(img, 1000, hist);
        uint32_t total = 0U;
        for (int i = 0; i < 256; i++)
        {
            total += hist[i];
        }

        CHECK_INT(total, 1000);
        CHECK_INT(hist[40], 120);

        uint8_t level = vis_otsu_level(hist, 1000);
        CHECK((level >= 44) && (level < 200));

        vis_equalize_lut(hist, 1000, lut);
        CHECK_INT(lut[40], 0);
        CHECK_INT(lut[206], 255);
        for (int i = 1; i < 256; i++)
        {
            CHECK(lut[i] >= lut[i - 1]);
        }

        vis_apply_lut(img, eq, 1000, lut);
        CHECK_INT(eq[0], lut[img[0]]);

        /* A flat image stays as it is. */
        memset(img, 77, sizeof(img));
        vis_histogram(img, 1000, hist);
        vis_equalize_lut(hist, 1000, lut);
        CHECK_INT(lut[77], 77);
    }
}

TEST_MAIN_BEGIN("test_vision")

test_convert();
test_filters();

TEST_MAIN_END
