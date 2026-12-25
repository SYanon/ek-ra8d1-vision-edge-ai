/*
 * camera.h - OV3640 camera module on the CEU (capture engine unit)
 *
 * The sensor delivers 640 x 480 pixels in YCbCr 4:2:2. The CEU stores the
 * byte stream as it arrives, so a frame is laid out like this:
 *
 *     byte 4n + 0   Cb   shared by pixels 2n and 2n + 1
 *     byte 4n + 1   Y    pixel 2n
 *     byte 4n + 2   Cr   shared by pixels 2n and 2n + 1
 *     byte 4n + 3   Y    pixel 2n + 1
 *
 * Three buffers rotate between "being captured", "newest complete frame" and
 * "held by the application", so capture never waits for the application and
 * the application never sees a frame that is still being written.
 */
#ifndef BOARD_CAMERA_H
#define BOARD_CAMERA_H

#include <stdbool.h>
#include <stdint.h>

#define CAMERA_WIDTH          (640)
#define CAMERA_HEIGHT         (480)
#define CAMERA_FRAME_BYTES    (CAMERA_WIDTH * CAMERA_HEIGHT * 2)

typedef struct
{
    bool     present;                  /* the sensor answered on I2C              */
    uint16_t chip_id;                  /* 0x364C for an OV3640                    */
    uint32_t frames;                   /* frames captured since camera_init()     */
    uint32_t errors;                   /* interrupts that reported lost data or a stopped capture */
    uint32_t sync_events;              /* interrupts of the sync signal supervision, see camera.c */
    uint32_t event_kinds;              /* CEU event bits of every such interrupt so far           */
    uint32_t restarts;                 /* times the capture unit was reopened     */
    uint32_t verify_mismatches;        /* register read back differences at init  */
    bool     test_pattern;
} camera_stats_t;

int             camera_init(void);

/* Returns the newest frame that has not been handed out yet, waiting up to
 * timeout_ms for one. NULL on timeout. The frame stays valid until
 * camera_release() or the next camera_acquire(). */
const uint8_t * camera_acquire(uint32_t timeout_ms);
void            camera_release(void);

/* Switches the sensor between the live image and its built-in colour bars. */
int             camera_set_test_pattern(bool on);
void            camera_get_stats(camera_stats_t * stats);

/* Expected colour of test pattern bar 0..7 (left to right) as Y, Cb, Cr. */
void            camera_test_bar(int bar, uint8_t * y, uint8_t * cb, uint8_t * cr);

#endif
