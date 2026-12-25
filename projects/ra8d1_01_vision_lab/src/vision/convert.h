/*
 * convert.h - turns camera frames into images for the display and for analysis
 *
 * Input is always one camera frame as described in board/camera.h: 640 x 480
 * pixels, 2 bytes per pixel, byte order Cb Y Cr Y.
 *
 * The LCD is 480 pixels wide, so the preview is 480 x 360: exactly 3/4 of the
 * camera size in both directions. Every 4 x 4 block of camera pixels becomes
 * 3 x 3 output pixels. The functions weight the source pixels by the area
 * they cover (a box filter), which avoids the jagged edges that dropping
 * every fourth pixel would give.
 */
#ifndef VISION_CONVERT_H
#define VISION_CONVERT_H

#include <stdbool.h>
#include <stdint.h>

#define VIS_CAM_WIDTH        (640)
#define VIS_CAM_HEIGHT       (480)
#define VIS_PREVIEW_WIDTH    (480)
#define VIS_PREVIEW_HEIGHT   (360)

/* Camera frame to 480 x 360 RGB565. dst_stride is the distance between output rows in pixels.
 * mirror = true flips left and right (like a mirror, natural when the camera faces the user). */
void vis_yuv_to_rgb565_preview(const uint8_t * yuv, uint16_t * dst, int dst_stride, bool mirror);

/* Camera frame to 480 x 360 gray (the luma channel only). */
void vis_yuv_to_gray_preview(const uint8_t * yuv, uint8_t * dst, bool mirror);

/* Averages block x block luma pixels into one output pixel, starting at camera position (x0, y0).
 * Example: x0 = 80, y0 = 0, block = 5, out 96 x 96 turns the centre 480 x 480 square into a 96 x 96 image. */
void vis_yuv_to_gray_blocks(const uint8_t * yuv, int x0, int y0, int block, uint8_t * dst, int out_w, int out_h);

/* One pixel, full range BT.601 as produced by the sensor. */
uint16_t vis_ycbcr_to_rgb565(int y, int cb, int cr);

#endif
