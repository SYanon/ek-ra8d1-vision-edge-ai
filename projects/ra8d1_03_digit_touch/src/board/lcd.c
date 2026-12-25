/*
 * lcd.c - MIPI DSI panel bring-up and double buffered frame output
 *
 * Start-up order (the same as in the Renesas mipi_dsi example):
 *   1. R_GLCDC_Open()   configures the GLCDC and opens the MIPI DSI host and PHY
 *   2. hardware reset   one line resets the panel and the touch controller
 *   3. init table       sent as DSI commands in low power mode
 *   4. R_GLCDC_Start()  switches the link to video mode and starts scanning
 *
 * Low power commands are refused by the DSI driver once video is running,
 * which is why the table must go out between step 1 and step 4.
 */
#include <string.h>

#include "hal_data.h"

#include "board/board.h"
#include "board/console.h"
#include "board/lcd.h"

#define LCD_PIN_RESET        BSP_IO_PORT_10_PIN_01 /* shared by the panel and the touch controller */
#define LCD_PIN_TOUCH_INT    BSP_IO_PORT_05_PIN_10
#define LCD_PIN_BACKLIGHT    BSP_IO_PORT_04_PIN_04

#define LCD_FB_BYTES         ((uint32_t) sizeof(g_lcd_fb[0]))
#define LCD_COMMAND_WAIT_MS  (100U)
#define LCD_VSYNC_WAIT_MS    (100U)
#define LCD_DELAY_MARGIN_MS  (2U)

/* Status bits of a low power command sequence that report a failure. The other bits ("all actions
 * finished", "all descriptors finished") are progress reports and arrive in interrupts of their own. */
#define LCD_DSI_FAILURE_BITS ((uint32_t) MIPI_DSI_SEQUENCE_STATUS_DESCRIPTOR_ABORT |      \
                              (uint32_t) MIPI_DSI_SEQUENCE_STATUS_SIZE_ERROR |            \
                              (uint32_t) MIPI_DSI_SEQUENCE_STATUS_TX_INTERNAL_BUS_ERROR | \
                              (uint32_t) MIPI_DSI_SEQUENCE_STATUS_RX_FATAL_ERROR |        \
                              (uint32_t) MIPI_DSI_SEQUENCE_STATUS_RX_FAIL |               \
                              (uint32_t) MIPI_DSI_SEQUENCE_STATUS_RX_PACKET_DATA_FAIL |   \
                              (uint32_t) MIPI_DSI_SEQUENCE_STATUS_RX_CORRECTABLE_ERROR |  \
                              (uint32_t) MIPI_DSI_SEQUENCE_STATUS_RX_ACK_AND_ERROR)

/* The frame buffer geometry comes from the FSP configuration. Stop the build if it does not match lcd.h. */
#if (DISPLAY_HSIZE_INPUT0 != LCD_WIDTH) || (DISPLAY_VSIZE_INPUT0 != LCD_HEIGHT)
 #error "The GLCDC layer size in the FSP configuration must be 480 x 854"
#endif
#if (DISPLAY_BUFFER_STRIDE_BYTES_INPUT0 != (LCD_WIDTH * 2))
 #error "The GLCDC layer must be RGB565 without line padding"
#endif

typedef enum
{
    LCD_STEP_DCS_SHORT_0,              /* DCS short write without parameter       */
    LCD_STEP_DCS_SHORT_1,              /* DCS short write with one parameter      */
    LCD_STEP_DCS_LONG,                 /* DCS long write                          */
    LCD_STEP_DELAY_MS,                 /* wait, the length field is the time      */
    LCD_STEP_END
} lcd_step_kind_t;

typedef struct
{
    uint8_t kind;                      /* lcd_step_kind_t                         */
    uint8_t length;                    /* payload bytes or delay in milliseconds  */
    uint8_t data[6];
} lcd_init_step_t;

static const lcd_init_step_t s_init_table[] =
{
#include "board/lcd_init_table.h"
};

static volatile bool     s_dsi_done;
static volatile uint32_t s_dsi_errors;
static volatile uint32_t s_vsync_count;
static uint32_t          s_back = 1U;  /* index of the buffer the application draws into */
static bool              s_running;
static int               s_setup_result = BOARD_OK;

/* Called by the FSP from the GLCDC line detect interrupt, once per frame when the last visible line has been
 * sent. From here until the next frame starts the panel reads no pixel data. */
void lcd_glcdc_callback (display_callback_args_t * p_args)
{
    if (DISPLAY_EVENT_LINE_DETECTION == p_args->event)
    {
        s_vsync_count++;
    }
}

/* Called by the FSP from the MIPI DSI interrupts. */
void lcd_dsi_callback (mipi_dsi_callback_args_t * p_args)
{
    switch (p_args->event)
    {
        case MIPI_DSI_EVENT_SEQUENCE_0:
        {
            uint32_t status = (uint32_t) p_args->tx_status;

            if (0U != (status & LCD_DSI_FAILURE_BITS))
            {
                s_dsi_errors++;
            }

            if (0U != (status & (uint32_t) MIPI_DSI_SEQUENCE_STATUS_DESCRIPTORS_FINISHED))
            {
                s_dsi_done = true;
            }

            break;
        }

        case MIPI_DSI_EVENT_FATAL:
        {
            s_dsi_errors++;
            break;
        }

        default:
        {
            /* Video, receive and PHY events need no action here. */
            break;
        }
    }
}

/* Reset pulse for the panel. The touch controller sits on the same reset line and samples its INT pin while
 * reset is released: INT high selects I2C address 0x14, the address touch.c tries first. */
static void panel_reset (void)
{
    R_IOPORT_PinWrite(&g_ioport_ctrl, LCD_PIN_RESET, BSP_IO_LEVEL_LOW);
    R_IOPORT_PinCfg(&g_ioport_ctrl, LCD_PIN_TOUCH_INT,
                    (uint32_t) IOPORT_CFG_PORT_DIRECTION_OUTPUT | (uint32_t) IOPORT_CFG_PORT_OUTPUT_LOW);
    board_delay_us(200U);
    R_IOPORT_PinWrite(&g_ioport_ctrl, LCD_PIN_TOUCH_INT, BSP_IO_LEVEL_HIGH);
    board_delay_us(200U);
    R_IOPORT_PinWrite(&g_ioport_ctrl, LCD_PIN_RESET, BSP_IO_LEVEL_HIGH);
    board_delay_ms(10U);
    R_IOPORT_PinWrite(&g_ioport_ctrl, LCD_PIN_TOUCH_INT, BSP_IO_LEVEL_LOW);
    board_delay_ms(100U);

    /* Give INT back to the touch controller (same setting as in the pin configuration). */
    R_IOPORT_PinCfg(&g_ioport_ctrl, LCD_PIN_TOUCH_INT,
                    (uint32_t) IOPORT_CFG_IRQ_ENABLE | (uint32_t) IOPORT_CFG_PORT_DIRECTION_INPUT);
}

/* Sends one DSI command in low power mode and waits until the host reports it as sent. */
static int dsi_command (mipi_cmd_id_t id, const uint8_t * data, uint8_t length)
{
    mipi_dsi_cmd_t cmd =
    {
        .channel     = 0U,
        .cmd_id      = id,
        .flags       = MIPI_DSI_CMD_FLAG_LOW_POWER,
        .tx_len      = length,
        .p_tx_buffer = data,
        .p_rx_buffer = NULL,
    };

    s_dsi_done = false;

    fsp_err_t err = R_MIPI_DSI_Command(&g_mipi_dsi0_ctrl, &cmd);
    if (FSP_SUCCESS != err)
    {
        board_set_driver_error((int) err);

        return BOARD_ERR_DRIVER;
    }

    uint32_t start = board_millis();
    while (!s_dsi_done)
    {
        if ((uint32_t) (board_millis() - start) > LCD_COMMAND_WAIT_MS)
        {
            return BOARD_ERR_TIMEOUT;
        }
    }

    return BOARD_OK;
}

static int send_init_table (void)
{
    int result = BOARD_OK;

    for (const lcd_init_step_t * p_step = s_init_table; LCD_STEP_END != p_step->kind; p_step++)
    {
        int step_result = BOARD_OK;

        switch (p_step->kind)
        {
            case LCD_STEP_DELAY_MS:
            {
                /* The table gives the shortest wait the panel needs. A little more does no harm and
                 * keeps this wait from being shorter than the one in the Renesas example. */
                board_delay_ms((uint32_t) p_step->length + LCD_DELAY_MARGIN_MS);
                break;
            }

            case LCD_STEP_DCS_SHORT_0:
            {
                step_result = dsi_command(MIPI_CMD_ID_DCS_SHORT_WRITE_0_PARAM, p_step->data, p_step->length);
                break;
            }

            case LCD_STEP_DCS_SHORT_1:
            {
                step_result = dsi_command(MIPI_CMD_ID_DCS_SHORT_WRITE_1_PARAM, p_step->data, p_step->length);
                break;
            }

            default:
            {
                step_result = dsi_command(MIPI_CMD_ID_DCS_LONG_WRITE, p_step->data, p_step->length);
                break;
            }
        }

        /* Keep going after a failure so that one lost command does not leave the panel dark,
         * but remember the first problem for the caller. */
        if ((BOARD_OK != step_result) && (BOARD_OK == result))
        {
            result = step_result;
        }
    }

    return result;
}

int lcd_init (void)
{
    /* The SDRAM section is not cleared at start-up. Begin with two black frames. */
    memset(g_lcd_fb, 0, sizeof(g_lcd_fb));
    board_cache_clean(g_lcd_fb, (uint32_t) sizeof(g_lcd_fb));

    fsp_err_t err = R_GLCDC_Open(&g_display_ctrl, &g_display_cfg);
    if (FSP_SUCCESS != err)
    {
        board_set_driver_error((int) err);

        return BOARD_ERR_DRIVER;
    }

    panel_reset();

    /* A command that was not confirmed is remembered for the diagnostics and does not stop the start-up,
     * because the panel may work all the same. */
    s_setup_result = send_init_table();

    err = R_GLCDC_Start(&g_display_ctrl);
    if (FSP_SUCCESS != err)
    {
        board_set_driver_error((int) err);

        return BOARD_ERR_DRIVER;
    }

    s_running = true;
    s_back    = 1U;                    /* the GLCDC configuration starts with buffer 0 on screen */

    /* Let the panel take two black frames before the light comes on. */
    lcd_wait_vsync();
    lcd_wait_vsync();
    lcd_backlight(true);

    return BOARD_OK;
}

int lcd_setup_result (void)
{
    return s_setup_result;
}

uint16_t * lcd_back_buffer (void)
{
    return (uint16_t *) (void *) g_lcd_fb[s_back];
}

uint16_t * lcd_front_buffer (void)
{
    return (uint16_t *) (void *) g_lcd_fb[s_back ^ 1U];
}

uint32_t lcd_vsync_count (void)
{
    return s_vsync_count;
}

void lcd_wait_vsync (void)
{
    uint32_t seen  = s_vsync_count;
    uint32_t start = board_millis();

    while ((seen == s_vsync_count) && ((uint32_t) (board_millis() - start) < LCD_VSYNC_WAIT_MS))
    {
        /* wait for the line detect interrupt */
    }
}

void lcd_present (void)
{
    uint8_t * p_new = g_lcd_fb[s_back];

    if (!s_running)
    {
        return;
    }

    /* The GLCDC reads SDRAM directly and does not see what is still in the CPU data cache. */
    board_cache_clean(p_new, LCD_FB_BYTES);

    /* The new address is taken over at the start of the next frame. A request is refused while the
     * previous one is still waiting for that moment, so retry for up to three frames. */
    uint32_t  start = board_millis();
    uint32_t  seen  = s_vsync_count;
    fsp_err_t err   = R_GLCDC_BufferChange(&g_display_ctrl, p_new, DISPLAY_FRAME_LAYER_1);

    while ((FSP_ERR_INVALID_UPDATE_TIMING == err) && ((uint32_t) (board_millis() - start) < 50U))
    {
        seen = s_vsync_count;
        err  = R_GLCDC_BufferChange(&g_display_ctrl, p_new, DISPLAY_FRAME_LAYER_1);
    }

    if (FSP_SUCCESS != err)
    {
        board_set_driver_error((int) err);

        return;
    }

    /* Wait for the end of the frame that is being scanned out. After that the old front buffer is not
     * read again and becomes the new back buffer. */
    while ((seen == s_vsync_count) && ((uint32_t) (board_millis() - start) < LCD_VSYNC_WAIT_MS))
    {
        /* wait for the line detect interrupt */
    }

    s_back ^= 1U;
}

void lcd_backlight (bool on)
{
    R_IOPORT_PinWrite(&g_ioport_ctrl, LCD_PIN_BACKLIGHT, on ? BSP_IO_LEVEL_HIGH : BSP_IO_LEVEL_LOW);
}

uint32_t lcd_dsi_error_count (void)
{
    return s_dsi_errors;
}
