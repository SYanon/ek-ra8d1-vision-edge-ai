/*
 * i2c_bus.c - blocking I2C master on IIC channel 1 (camera and touch controller)
 *
 * The FSP driver works with interrupts and reports the end of a transfer
 * through a callback. The helpers below start a transfer and wait for that
 * callback with a timeout, which gives simple blocking calls for the main loop.
 */
#include "hal_data.h"

#include "board/board.h"
#include "board/i2c_bus.h"

#define I2C_TIMEOUT_MS    (50U)

/* SDA1 is P511 and SCL1 is P512. The values match the pin configuration. */
#define I2C_SDA_PIN       BSP_IO_PORT_05_PIN_11
#define I2C_SCL_PIN       BSP_IO_PORT_05_PIN_12
#define I2C_PIN_CFG_BUS   ((uint32_t) IOPORT_CFG_DRIVE_MID | (uint32_t) IOPORT_CFG_NMOS_ENABLE |      \
                           (uint32_t) IOPORT_CFG_PERIPHERAL_PIN | (uint32_t) IOPORT_CFG_PULLUP_ENABLE | \
                           (uint32_t) IOPORT_PERIPHERAL_IIC)
#define I2C_PIN_CFG_IN    ((uint32_t) IOPORT_CFG_PORT_DIRECTION_INPUT | (uint32_t) IOPORT_CFG_PULLUP_ENABLE)
#define I2C_PIN_CFG_OUT   ((uint32_t) IOPORT_CFG_PORT_DIRECTION_OUTPUT | (uint32_t) IOPORT_CFG_NMOS_ENABLE | \
                           (uint32_t) IOPORT_CFG_PULLUP_ENABLE | (uint32_t) IOPORT_CFG_PORT_OUTPUT_HIGH)

static volatile bool               s_done;
static volatile i2c_master_event_t s_event;
static bool    s_open;
static uint8_t s_addr;                 /* slave address the driver is set to */

/* Called by the FSP from the IIC1 interrupts. */
void i2c_bus_callback (i2c_master_callback_args_t * p_args)
{
    s_event = p_args->event;
    s_done  = true;
}

static bool sda_is_high (void)
{
    bsp_io_level_t level = BSP_IO_LEVEL_HIGH;

    R_IOPORT_PinRead(&g_ioport_ctrl, I2C_SDA_PIN, &level);

    return BSP_IO_LEVEL_HIGH == level;
}

/* A device that was interrupted in the middle of a read (for example by a debugger reset of the MCU) keeps SDA low
 * and blocks the bus. Clocking SCL by hand lets it finish its byte and release SDA. */
static void bus_release (void)
{
    R_IOPORT_PinCfg(&g_ioport_ctrl, I2C_SDA_PIN, I2C_PIN_CFG_IN);
    R_IOPORT_PinCfg(&g_ioport_ctrl, I2C_SCL_PIN, I2C_PIN_CFG_OUT);
    board_delay_us(10U);

    for (uint32_t i = 0U; (i < 9U) && !sda_is_high(); i++)
    {
        R_IOPORT_PinWrite(&g_ioport_ctrl, I2C_SCL_PIN, BSP_IO_LEVEL_LOW);
        board_delay_us(5U);
        R_IOPORT_PinWrite(&g_ioport_ctrl, I2C_SCL_PIN, BSP_IO_LEVEL_HIGH);
        board_delay_us(5U);
    }

    /* Stop condition: SDA rises while SCL is high. */
    R_IOPORT_PinWrite(&g_ioport_ctrl, I2C_SCL_PIN, BSP_IO_LEVEL_LOW);
    board_delay_us(5U);
    R_IOPORT_PinCfg(&g_ioport_ctrl, I2C_SDA_PIN,
                    (uint32_t) IOPORT_CFG_PORT_DIRECTION_OUTPUT | (uint32_t) IOPORT_CFG_NMOS_ENABLE |
                    (uint32_t) IOPORT_CFG_PULLUP_ENABLE | (uint32_t) IOPORT_CFG_PORT_OUTPUT_LOW);
    board_delay_us(5U);
    R_IOPORT_PinWrite(&g_ioport_ctrl, I2C_SCL_PIN, BSP_IO_LEVEL_HIGH);
    board_delay_us(5U);
    R_IOPORT_PinWrite(&g_ioport_ctrl, I2C_SDA_PIN, BSP_IO_LEVEL_HIGH);
    board_delay_us(5U);

    /* Hand both pins back to the IIC peripheral. */
    R_IOPORT_PinCfg(&g_ioport_ctrl, I2C_SDA_PIN, I2C_PIN_CFG_BUS);
    R_IOPORT_PinCfg(&g_ioport_ctrl, I2C_SCL_PIN, I2C_PIN_CFG_BUS);
}

int i2c_bus_init (void)
{
    if (s_open)
    {
        return BOARD_OK;
    }

    bus_release();

    fsp_err_t err = R_IIC_MASTER_Open(&g_i2c_bus_ctrl, &g_i2c_bus_cfg);
    if (FSP_SUCCESS != err)
    {
        board_set_driver_error((int) err);

        return BOARD_ERR_DRIVER;
    }

    s_addr = (uint8_t) g_i2c_bus_cfg.slave;
    s_open = true;

    return BOARD_OK;
}

static int select_device (uint8_t addr)
{
    if (!s_open)
    {
        return BOARD_ERR_STATE;
    }

    if (addr != s_addr)
    {
        fsp_err_t err = R_IIC_MASTER_SlaveAddressSet(&g_i2c_bus_ctrl, addr, I2C_MASTER_ADDR_MODE_7BIT);
        if (FSP_SUCCESS != err)
        {
            board_set_driver_error((int) err);

            return BOARD_ERR_DRIVER;
        }

        s_addr = addr;
    }

    return BOARD_OK;
}

/* Waits for the callback of the transfer that was just started. */
static int wait_for (fsp_err_t start_result, i2c_master_event_t expected)
{
    int result = BOARD_OK;

    if (FSP_SUCCESS != start_result)
    {
        board_set_driver_error((int) start_result);
        result = BOARD_ERR_DRIVER;
    }
    else
    {
        uint32_t start = board_millis();

        while (!s_done)
        {
            if ((uint32_t) (board_millis() - start) > I2C_TIMEOUT_MS)
            {
                result = BOARD_ERR_TIMEOUT;
                break;
            }
        }

        if ((BOARD_OK == result) && (expected != s_event))
        {
            /* The driver reports a missing acknowledge as an aborted transfer. */
            result = BOARD_ERR_NACK;
        }
    }

    if (BOARD_OK != result)
    {
        /* Returns the driver and the peripheral to a clean idle state. */
        R_IIC_MASTER_Abort(&g_i2c_bus_ctrl);
    }

    return result;
}

int i2c_bus_write (uint8_t addr, const uint8_t * data, uint32_t len)
{
    int result = select_device(addr);

    if (BOARD_OK == result)
    {
        s_done = false;
        result = wait_for(R_IIC_MASTER_Write(&g_i2c_bus_ctrl, (uint8_t *) (uintptr_t) data, len, false),
                          I2C_MASTER_EVENT_TX_COMPLETE);
    }

    return result;
}

int i2c_bus_read (uint8_t addr, uint8_t * data, uint32_t len)
{
    int result = select_device(addr);

    if (BOARD_OK == result)
    {
        s_done = false;
        result = wait_for(R_IIC_MASTER_Read(&g_i2c_bus_ctrl, data, len, false), I2C_MASTER_EVENT_RX_COMPLETE);
    }

    return result;
}

int i2c_bus_write_read (uint8_t addr, const uint8_t * wdata, uint32_t wlen, uint8_t * rdata, uint32_t rlen)
{
    int result = select_device(addr);

    if (BOARD_OK == result)
    {
        /* "true" keeps the bus: the read below then begins with a repeated start. */
        s_done = false;
        result = wait_for(R_IIC_MASTER_Write(&g_i2c_bus_ctrl, (uint8_t *) (uintptr_t) wdata, wlen, true),
                          I2C_MASTER_EVENT_TX_COMPLETE);
    }

    if (BOARD_OK == result)
    {
        s_done = false;
        result = wait_for(R_IIC_MASTER_Read(&g_i2c_bus_ctrl, rdata, rlen, false), I2C_MASTER_EVENT_RX_COMPLETE);
    }

    return result;
}

bool i2c_bus_probe (uint8_t addr)
{
    /* A one byte read changes nothing in the device. */
    uint8_t dummy = 0U;

    return BOARD_OK == i2c_bus_read(addr, &dummy, 1U);
}
