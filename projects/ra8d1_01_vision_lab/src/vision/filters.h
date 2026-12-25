/*
 * filters.h - image kernels on 8 bit gray images, each in two versions
 *
 *   *_scalar   plain C, kept free of compiler vectorisation as the baseline
 *   *_helium   hand written with Arm Helium (M-profile Vector Extension)
 *              intrinsics, 16 pixels or 8 pixels per instruction
 *
 * The functions without a suffix call the version selected with
 * vis_set_impl(). Helium is only selectable when vis_selftest() has shown
 * that both versions give identical results on this very chip, so a wrong
 * vector kernel can never go unnoticed.
 */
#ifndef VISION_FILTERS_H
#define VISION_FILTERS_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    VIS_IMPL_SCALAR = 0,
    VIS_IMPL_HELIUM = 1
} vis_impl_t;

/* Bits of the vis_selftest() result, one per kernel that disagreed. */
#define VIS_KERNEL_ABSDIFF      (1U << 0)
#define VIS_KERNEL_THRESHOLD    (1U << 1)
#define VIS_KERNEL_SUM          (1U << 2)
#define VIS_KERNEL_COUNT        (1U << 3)
#define VIS_KERNEL_SOBEL        (1U << 4)
#define VIS_KERNEL_NOT_BUILT    (1U << 31)  /* this build has no Helium code */

/* True if the Helium versions are compiled in (always on the RA8D1). */
bool       vis_helium_built(void);

/* Runs every kernel in both versions on test data. Returns 0 if all results match. */
uint32_t   vis_selftest(void);

/* Selects the version used by the functions without suffix. A request for Helium is refused
 * (scalar stays selected) unless vis_selftest() has passed. Returns the version now in use. */
vis_impl_t vis_set_impl(vis_impl_t impl);
vis_impl_t vis_get_impl(void);

/* dst[i] = |a[i] - b[i]| */
void     vis_absdiff(const uint8_t * a, const uint8_t * b, uint8_t * dst, uint32_t n);
void     vis_absdiff_scalar(const uint8_t * a, const uint8_t * b, uint8_t * dst, uint32_t n);
void     vis_absdiff_helium(const uint8_t * a, const uint8_t * b, uint8_t * dst, uint32_t n);

/* dst[i] = (src[i] > level) ? 255 : 0 */
void     vis_threshold(const uint8_t * src, uint8_t * dst, uint32_t n, uint8_t level);
void     vis_threshold_scalar(const uint8_t * src, uint8_t * dst, uint32_t n, uint8_t level);
void     vis_threshold_helium(const uint8_t * src, uint8_t * dst, uint32_t n, uint8_t level);

/* Sum of all pixels (n up to 16 million). */
uint32_t vis_sum(const uint8_t * src, uint32_t n);
uint32_t vis_sum_scalar(const uint8_t * src, uint32_t n);
uint32_t vis_sum_helium(const uint8_t * src, uint32_t n);

/* Number of pixels brighter than level. */
uint32_t vis_count_above(const uint8_t * src, uint32_t n, uint8_t level);
uint32_t vis_count_above_scalar(const uint8_t * src, uint32_t n, uint8_t level);
uint32_t vis_count_above_helium(const uint8_t * src, uint32_t n, uint8_t level);

/* Sobel edge strength |gx| + |gy|, limited to 255. The one pixel border of dst is set to 0. */
void     vis_sobel(const uint8_t * src, uint8_t * dst, int w, int h);
void     vis_sobel_scalar(const uint8_t * src, uint8_t * dst, int w, int h);
void     vis_sobel_helium(const uint8_t * src, uint8_t * dst, int w, int h);

/* Kernels with a scalar version only. */
void     vis_histogram(const uint8_t * src, uint32_t n, uint32_t hist[256]);
void     vis_apply_lut(const uint8_t * src, uint8_t * dst, uint32_t n, const uint8_t lut[256]);

/* Builds the lookup table for histogram equalisation from a histogram over n pixels. */
void     vis_equalize_lut(const uint32_t hist[256], uint32_t n, uint8_t lut[256]);

/* Threshold that best separates dark and bright pixels (Otsu's method). */
uint8_t  vis_otsu_level(const uint32_t hist[256], uint32_t n);

#endif
