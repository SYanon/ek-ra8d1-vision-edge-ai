/*
 * touch.h - GT911 capacitive touch controller of the LCD board
 *
 * The controller is polled over I2C from the main loop. Its configuration is
 * left untouched: the resolution it reports is read once and used to scale
 * the coordinates to LCD pixels.
 */
#ifndef BOARD_TOUCH_H
#define BOARD_TOUCH_H

#include <stdbool.h>
#include <stdint.h>

#define TOUCH_MAX_POINTS    (5)

typedef struct
{
    int16_t x;                         /* 0 .. LCD_WIDTH - 1  */
    int16_t y;                         /* 0 .. LCD_HEIGHT - 1 */
} touch_point_t;

typedef struct
{
    bool     present;
    uint8_t  i2c_addr;
    char     product_id[5];            /* "911" */
    uint16_t firmware;
    uint16_t x_max;                    /* resolution in the controller configuration */
    uint16_t y_max;
    uint8_t  config_version;
} touch_info_t;

int                  touch_init(void);

/* Number of fingers written to points[] (0 if none), or a negative error. */
int                  touch_read(touch_point_t * points, int max_points);
const touch_info_t * touch_info(void);

#endif
