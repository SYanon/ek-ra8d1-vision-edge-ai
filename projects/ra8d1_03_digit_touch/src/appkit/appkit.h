/*
 * appkit.h - the few steps every application in this collection repeats
 *
 * Start-up (console banner, display, touch, camera with clear messages when
 * a device is missing) and the frame loop (get the buffer to draw into, read
 * the touch panel, show the result).
 */
#ifndef APPKIT_APPKIT_H
#define APPKIT_APPKIT_H

#include <stdbool.h>
#include <stdint.h>

#include "board/touch.h"
#include "gfx/gfx.h"
#include "gfx/ui.h"

#define APPKIT_TOUCH     (1U << 0)
#define APPKIT_CAMERA    (1U << 1)

/* Layout shared by all applications: a title bar at the top, a button row at the bottom. */
#define APPKIT_TOP       (40)
#define APPKIT_TABS_H    (48)

typedef struct
{
    gfx_surface_t screen;              /* the frame being drawn                         */
    ui_input_t    touch;               /* first finger, in the form the widgets expect  */
    touch_point_t points[TOUCH_MAX_POINTS];
    int           point_count;
    uint32_t      now_ms;
    uint32_t      frame_number;
    uint32_t      fps_x10;             /* screen updates per second, times ten          */
} appkit_frame_t;

/* Prints the banner, starts the display (stops with a fast red blink if that fails) and the requested
 * devices. Returns the devices that answered, as a mask of APPKIT_TOUCH and APPKIT_CAMERA. */
uint32_t appkit_start(const char * app_name, uint32_t devices);

/* For an application that starts the touch panel itself instead of using appkit_start(). */
void appkit_touch_ready(bool ready);

/* Call at the start of every frame, draw into f->screen, then call appkit_end(). The frame structure must
 * keep its content between calls (make it static): it holds the touch state of the previous frame. */
void appkit_begin(appkit_frame_t * f);
void appkit_end(appkit_frame_t * f);

/* Title bar with the frame rate on the right. Returns the y position below it. */
int appkit_header(appkit_frame_t * f, const char * title);

/* A centred message box, used when a device is missing. */
void appkit_message(appkit_frame_t * f, int y, const char * title, const char * const * lines, int count,
                    gfx_color_t color);

/* Lines that explain how to get the camera working. */
void appkit_camera_missing(appkit_frame_t * f, int y);

#endif
