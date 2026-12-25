/*
 * touch.c - GT911 capacitive touch controller, polled over I2C
 *
 * Register map used here (all addresses are 16 bit, high byte first):
 *   0x8047        configuration version
 *   0x8048..4B    X and Y resolution the controller reports (little endian)
 *   0x8140..43    product id as text, "911"
 *   0x8144..45    firmware version (little endian)
 *   0x814E        status: bit 7 = new data ready, bits 3..0 = number of fingers
 *   0x814F..      one 8 byte record per finger: id, x low, x high, y low, y high, size low, size high, reserved
 *
 * The controller sets bit 7 when it has a new report. The host reads the
 * records and writes 0 to 0x814E to acknowledge. Without the acknowledge the
 * controller never updates the coordinates again.
 */
#include <string.h>

#include "board/board.h"
#include "board/i2c_bus.h"
#include "board/lcd.h"
#include "board/touch.h"

#define GT911_ADDR_A          (0x14U)  /* selected by lcd.c during reset */
#define GT911_ADDR_B          (0x5DU)  /* the other possible address     */

#define GT911_REG_CONFIG      (0x8047U)
#define GT911_REG_PRODUCT_ID  (0x8140U)
#define GT911_REG_STATUS      (0x814EU)
#define GT911_REG_POINTS      (0x814FU)

#define GT911_STATUS_READY    (0x80U)
#define GT911_POINT_BYTES     (8U)

/* A report that is older than this is treated as "finger lifted". The controller reports about every 10 ms
 * while a finger is down, so this only matters if a release report was missed. */
#define TOUCH_STALE_MS        (200U)

/* Set one of these to 1 if a panel variant reports mirrored or swapped axes. The touch test screen of the
 * bring-up project shows at once whether that is needed. */
#ifndef TOUCH_SWAP_XY
 #define TOUCH_SWAP_XY        (0)
#endif
#ifndef TOUCH_FLIP_X
 #define TOUCH_FLIP_X         (0)
#endif
#ifndef TOUCH_FLIP_Y
 #define TOUCH_FLIP_Y         (0)
#endif

static touch_info_t  s_info;
static touch_point_t s_points[TOUCH_MAX_POINTS];
static int           s_count;
static uint32_t      s_last_report_ms;

static int reg_read (uint16_t reg, uint8_t * data, uint32_t len)
{
    uint8_t addr[2] = {(uint8_t) (reg >> 8), (uint8_t) (reg & 0xFFU)};

    return i2c_bus_write_read(s_info.i2c_addr, addr, sizeof(addr), data, len);
}

static int reg_write8 (uint16_t reg, uint8_t value)
{
    uint8_t frame[3] = {(uint8_t) (reg >> 8), (uint8_t) (reg & 0xFFU), value};

    return i2c_bus_write(s_info.i2c_addr, frame, sizeof(frame));
}

/* Converts a raw coordinate pair to LCD pixels. */
static void to_pixels (uint32_t raw_x, uint32_t raw_y, touch_point_t * p_out)
{
#if TOUCH_SWAP_XY
    uint32_t tmp = raw_x;
    raw_x = raw_y;
    raw_y = tmp;
#endif

    int32_t x = (int32_t) raw_x;
    int32_t y = (int32_t) raw_y;

    /* Scale only if the controller is set up for a resolution other than the panel's. */
    if ((0U != s_info.x_max) && (LCD_WIDTH != s_info.x_max))
    {
        x = (int32_t) ((raw_x * (uint32_t) LCD_WIDTH) / s_info.x_max);
    }

    if ((0U != s_info.y_max) && (LCD_HEIGHT != s_info.y_max))
    {
        y = (int32_t) ((raw_y * (uint32_t) LCD_HEIGHT) / s_info.y_max);
    }

#if TOUCH_FLIP_X
    x = (LCD_WIDTH - 1) - x;
#endif
#if TOUCH_FLIP_Y
    y = (LCD_HEIGHT - 1) - y;
#endif

    if (x < 0)
    {
        x = 0;
    }

    if (x > (LCD_WIDTH - 1))
    {
        x = LCD_WIDTH - 1;
    }

    if (y < 0)
    {
        y = 0;
    }

    if (y > (LCD_HEIGHT - 1))
    {
        y = LCD_HEIGHT - 1;
    }

    p_out->x = (int16_t) x;
    p_out->y = (int16_t) y;
}

int touch_init (void)
{
    static const uint8_t candidates[2] = {GT911_ADDR_A, GT911_ADDR_B};
    uint8_t              id[6];
    int                  result = BOARD_ERR_NACK;

    memset(&s_info, 0, sizeof(s_info));
    s_count = 0;

    result = i2c_bus_init();
    if (BOARD_OK != result)
    {
        return result;
    }

    result = BOARD_ERR_NACK;
    for (uint32_t i = 0U; (i < sizeof(candidates)) && (BOARD_OK != result); i++)
    {
        s_info.i2c_addr = candidates[i];
        result          = reg_read(GT911_REG_PRODUCT_ID, id, sizeof(id));
    }

    if (BOARD_OK != result)
    {
        s_info.i2c_addr = 0U;

        return result;
    }

    memcpy(s_info.product_id, id, 4U);
    s_info.product_id[4] = '\0';
    s_info.firmware      = (uint16_t) (id[4] | ((uint16_t) id[5] << 8));

    uint8_t cfg[5];
    result = reg_read(GT911_REG_CONFIG, cfg, sizeof(cfg));
    if (BOARD_OK == result)
    {
        s_info.config_version = cfg[0];
        s_info.x_max          = (uint16_t) (cfg[1] | ((uint16_t) cfg[2] << 8));
        s_info.y_max          = (uint16_t) (cfg[3] | ((uint16_t) cfg[4] << 8));
    }

    /* Acknowledge anything that is pending so that the first poll sees fresh data. */
    (void) reg_write8(GT911_REG_STATUS, 0U);

    s_info.present = true;

    return ('9' == s_info.product_id[0]) ? BOARD_OK : BOARD_ERR_ID;
}

int touch_read (touch_point_t * points, int max_points)
{
    if (!s_info.present)
    {
        return BOARD_ERR_STATE;
    }

    uint8_t status = 0U;
    int     result = reg_read(GT911_REG_STATUS, &status, 1U);
    if (BOARD_OK != result)
    {
        s_count = 0;

        return result;
    }

    uint32_t now = board_millis();

    if (0U != (status & GT911_STATUS_READY))
    {
        uint32_t fingers = status & 0x0FU;
        if (fingers > TOUCH_MAX_POINTS)
        {
            fingers = TOUCH_MAX_POINTS;
        }

        if (fingers > 0U)
        {
            uint8_t raw[TOUCH_MAX_POINTS * GT911_POINT_BYTES];

            result = reg_read(GT911_REG_POINTS, raw, fingers * GT911_POINT_BYTES);
            if (BOARD_OK == result)
            {
                for (uint32_t i = 0U; i < fingers; i++)
                {
                    const uint8_t * p = &raw[i * GT911_POINT_BYTES];
                    to_pixels((uint32_t) p[1] | ((uint32_t) p[2] << 8), (uint32_t) p[3] | ((uint32_t) p[4] << 8),
                              &s_points[i]);
                }

                s_count = (int) fingers;
            }
        }
        else
        {
            s_count = 0;
        }

        s_last_report_ms = now;

        /* Acknowledge the report. */
        (void) reg_write8(GT911_REG_STATUS, 0U);
    }
    else if ((s_count > 0) && ((uint32_t) (now - s_last_report_ms) > TOUCH_STALE_MS))
    {
        s_count = 0;
    }
    else
    {
        /* No new report yet: the last known state still holds. */
    }

    int count = (s_count < max_points) ? s_count : max_points;
    for (int i = 0; i < count; i++)
    {
        points[i] = s_points[i];
    }

    return count;
}

const touch_info_t * touch_info (void)
{
    return &s_info;
}
