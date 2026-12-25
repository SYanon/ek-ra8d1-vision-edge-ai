/*
 * camera.c - OV3640 sensor set-up and frame capture with the CEU
 *
 * Signal path:
 *   GPT3 puts a 24 MHz clock on the sensor's XCLK pin. The sensor is set up
 *   over I2C and then drives the 8 bit parallel video port (pixel clock,
 *   HSYNC, VSYNC, D0..D7). The CEU stores the incoming bytes straight into
 *   SDRAM, one frame per R_CEU_CaptureStart() call, and raises an interrupt
 *   when the frame is complete. The next capture is started from that
 *   interrupt, so no frame of the sensor is skipped.
 */
#include <string.h>

#include "hal_data.h"

#include "board/board.h"
#include "board/camera.h"
#include "board/i2c_bus.h"

#define OV3640_I2C_ADDR        (0x3CU)
#define OV3640_REG_ID_HIGH     (0x300AU)
#define OV3640_REG_ID_LOW      (0x300BU)
#define OV3640_REG_SYSTEM      (0x3012U)
#define OV3640_SYSTEM_RESET    (0x80U)
#define OV3640_ID_HIGH         (0x36U)

#define CAMERA_PIN_POWER_DOWN  BSP_IO_PORT_07_PIN_04 /* low = sensor powered */
#define CAMERA_BUFFERS         (3)
#define CAMERA_STALL_MS        (1000U) /* no frame for this long: reopen the capture unit */

/* Capture events besides "frame end" and "frame start" come in two groups.
 *
 * Faults say that data was lost or that the capture stopped: the CEU could not store the data fast
 * enough, a new frame began before the old one was complete, or a write went outside the buffer.
 *
 * Sync events come from the supervision of the sync signals. R_CEU_Open() sets the supervised line
 * length and line count from the picture size (register CMCYR), which is not the length of a sensor
 * line with its blanking. These events may therefore occur with a healthy picture. Renesas' two camera
 * projects for this board leave them enabled and ignore them.
 *
 * Both groups are counted for the diagnostics and neither makes this driver throw a frame away. The
 * Renesas projects use every frame that ends, and a picture with a flaw says more than no picture. */
#define CAMERA_FAULT_EVENTS    ((uint32_t) CEU_EVENT_CRAM_OVERFLOW | (uint32_t) CEU_EVENT_VD_ERROR |     \
                                (uint32_t) CEU_EVENT_FIREWALL)
#define CAMERA_SYNC_EVENTS     ((uint32_t) CEU_EVENT_HD_MISMATCH | (uint32_t) CEU_EVENT_VD_MISMATCH |    \
                                (uint32_t) CEU_EVENT_HD_MISSING | (uint32_t) CEU_EVENT_VD_MISSING)

typedef struct
{
    uint16_t reg;
    uint8_t  value;
} ov3640_reg_t;

#include "board/ov3640_tables.h"

#define TEST_PATTERN_REGS      (sizeof(s_ov3640_test_pattern) / sizeof(s_ov3640_test_pattern[0]))

/* Frame buffers in SDRAM. The CEU needs 8 byte alignment, the cache maintenance calls need the buffers to
 * start and end on cache line boundaries. BOARD_SDRAM_NOINIT aligns to 64 bytes and the size is a multiple
 * of 64, so both hold. */
static uint8_t s_frame[CAMERA_BUFFERS][CAMERA_FRAME_BYTES] BOARD_SDRAM_NOINIT;

/* Buffer roles. -1 means "none". Written by the capture interrupt and, inside critical sections, by the
 * main loop. */
static volatile int32_t s_capturing;   /* being written by the CEU                       */
static volatile int32_t s_ready = -1;  /* newest complete frame nobody has taken yet     */
static volatile int32_t s_held  = -1;  /* handed out by camera_acquire()                 */
static volatile bool    s_armed;       /* the interrupt may use the buffer roles         */
static volatile bool    s_start_failed; /* the capture start after a frame end was refused */

static volatile uint32_t s_frame_count;
static volatile uint32_t s_faults;
static volatile uint32_t s_sync_events;
static volatile uint32_t s_event_kinds;
static volatile uint32_t s_last_frame_ms;

static camera_stats_t s_stats;
static bool           s_streaming;
static uint8_t        s_pattern_saved[TEST_PATTERN_REGS];

/*******************************************************************************************************************
 * Sensor registers
 ******************************************************************************************************************/

static int reg_write (uint16_t reg, uint8_t value)
{
    uint8_t frame[3] = {(uint8_t) (reg >> 8), (uint8_t) (reg & 0xFFU), value};

    return i2c_bus_write(OV3640_I2C_ADDR, frame, sizeof(frame));
}

static int reg_read (uint16_t reg, uint8_t * p_value)
{
    uint8_t addr[2] = {(uint8_t) (reg >> 8), (uint8_t) (reg & 0xFFU)};

    return i2c_bus_write_read(OV3640_I2C_ADDR, addr, sizeof(addr), p_value, 1U);
}

/* Writes a table and reads every register back. A value that reads back differently is counted but does
 * not stop the set-up, because the sensor may still work and the count is shown by the diagnostics. */
static int table_write (const ov3640_reg_t * p_table, uint32_t count)
{
    for (uint32_t i = 0U; i < count; i++)
    {
        uint8_t check  = 0U;
        int     result = reg_write(p_table[i].reg, p_table[i].value);

        if (BOARD_OK == result)
        {
            result = reg_read(p_table[i].reg, &check);
        }

        if (BOARD_OK != result)
        {
            return result;
        }

        if (check != p_table[i].value)
        {
            s_stats.verify_mismatches++;
        }
    }

    return BOARD_OK;
}

#define TABLE_WRITE(table)    table_write((table), (uint32_t) (sizeof(table) / sizeof((table)[0])))

/*******************************************************************************************************************
 * Capture
 ******************************************************************************************************************/

/* Called by the FSP from the CEU interrupt. Several events can arrive in one call. */
void camera_ceu_callback (capture_callback_args_t * p_args)
{
    uint32_t events = (uint32_t) p_args->event;

    if (!s_armed)
    {
        /* The capture unit is being opened or closed. The buffer roles are not valid yet. */
        return;
    }

    if (0U != (events & CAMERA_FAULT_EVENTS))
    {
        s_faults++;
    }

    if (0U != (events & CAMERA_SYNC_EVENTS))
    {
        s_sync_events++;
    }

    s_event_kinds |= events & (CAMERA_FAULT_EVENTS | CAMERA_SYNC_EVENTS);

    if (0U != (events & (uint32_t) CEU_EVENT_FRAME_END))
    {
        int32_t done = s_capturing;
        int32_t next;

        if (s_ready >= 0)
        {
            /* The application did not take the previous frame: recycle its buffer. */
            next = s_ready;
        }
        else
        {
            /* With three buffers there is always one that is neither complete nor held. */
            for (next = 0; next < (CAMERA_BUFFERS - 1); next++)
            {
                if ((next != done) && (next != s_held))
                {
                    break;
                }
            }
        }

        s_ready         = done;
        s_capturing     = next;
        s_last_frame_ms = board_millis();
        s_frame_count++;

        /* Capture the next frame of the sensor, as the Renesas quickstart does at this point. */
        s_start_failed = (FSP_SUCCESS != R_CEU_CaptureStart(&g_ceu_ctrl, s_frame[next]));
    }
    else if (s_start_failed || (0U != (events & CAMERA_FAULT_EVENTS)))
    {
        /* The capture may have stopped without a frame end. If it has, this starts it again into the
         * same buffer. While a capture is running or waiting for the next frame the driver refuses the
         * call and nothing changes. */
        if (FSP_SUCCESS == R_CEU_CaptureStart(&g_ceu_ctrl, s_frame[s_capturing]))
        {
            s_start_failed = false;
        }
    }
    else
    {
        /* The start of a frame or a sync event: nothing to do. */
    }
}

/* Opens the capture unit and starts the first capture. */
static int capture_begin (void)
{
    s_armed = false;

    fsp_err_t err = R_CEU_Open(&g_ceu_ctrl, &g_ceu_cfg);

    if (FSP_SUCCESS == err)
    {
        FSP_CRITICAL_SECTION_DEFINE;
        FSP_CRITICAL_SECTION_ENTER;

        /* Keep the buffer the application may still be reading. */
        s_ready        = -1;
        s_start_failed = false;
        s_capturing    = (0 == s_held) ? 1 : 0;
        err            = R_CEU_CaptureStart(&g_ceu_ctrl, s_frame[s_capturing]);
        s_armed        = (FSP_SUCCESS == err);

        FSP_CRITICAL_SECTION_EXIT;
    }

    if (FSP_SUCCESS != err)
    {
        board_set_driver_error((int) err);

        return BOARD_ERR_DRIVER;
    }

    s_last_frame_ms = board_millis();

    return BOARD_OK;
}

/*******************************************************************************************************************
 * Public functions
 ******************************************************************************************************************/

int camera_init (void)
{
    memset(&s_stats, 0, sizeof(s_stats));
    s_streaming   = false;
    s_armed       = false;
    s_frame_count = 0U;
    s_faults      = 0U;
    s_sync_events = 0U;
    s_event_kinds = 0U;

    /* 1. Sensor master clock. */
    fsp_err_t err = R_GPT_Open(&g_cam_clk_ctrl, &g_cam_clk_cfg);
    if ((FSP_SUCCESS == err) || (FSP_ERR_ALREADY_OPEN == err))
    {
        err = R_GPT_Start(&g_cam_clk_ctrl);
    }

    if (FSP_SUCCESS != err)
    {
        board_set_driver_error((int) err);

        return BOARD_ERR_DRIVER;
    }

    /* 2. Leave power down and give the sensor time to start. */
    R_IOPORT_PinWrite(&g_ioport_ctrl, CAMERA_PIN_POWER_DOWN, BSP_IO_LEVEL_LOW);
    board_delay_ms(20U);

    /* 3. Identify the sensor. */
    int result = i2c_bus_init();
    if (BOARD_OK != result)
    {
        return result;
    }

    uint8_t id_high = 0U;
    uint8_t id_low  = 0U;

    result = reg_read(OV3640_REG_ID_HIGH, &id_high);
    if (BOARD_OK == result)
    {
        result = reg_read(OV3640_REG_ID_LOW, &id_low);
    }

    if (BOARD_OK != result)
    {
        return result;
    }

    s_stats.present = true;
    s_stats.chip_id = (uint16_t) (((uint16_t) id_high << 8) | id_low);
    if (OV3640_ID_HIGH != id_high)
    {
        return BOARD_ERR_ID;
    }

    /* 4. Software reset, then the register tables in the order of the Renesas example. */
    result = reg_write(OV3640_REG_SYSTEM, OV3640_SYSTEM_RESET);
    board_delay_ms(10U);

    if (BOARD_OK == result)
    {
        result = TABLE_WRITE(s_ov3640_fmt_yuv422);
        board_delay_ms(50U);
    }

    if (BOARD_OK == result)
    {
        result = TABLE_WRITE(s_ov3640_qxga);
        board_delay_ms(50U);
    }

    if (BOARD_OK == result)
    {
        result = TABLE_WRITE(s_ov3640_vga);
        board_delay_ms(50U);
    }

    if (BOARD_OK != result)
    {
        return result;
    }

    /* 5. Start capturing. */
    s_held = -1;
    result = capture_begin();
    if (BOARD_OK == result)
    {
        s_streaming = true;
    }

    return result;
}

const uint8_t * camera_acquire (uint32_t timeout_ms)
{
    if (!s_streaming)
    {
        return NULL;
    }

    uint32_t start = board_millis();

    for ( ; ; )
    {
        int32_t taken = -1;

        FSP_CRITICAL_SECTION_DEFINE;
        FSP_CRITICAL_SECTION_ENTER;

        if (s_ready >= 0)
        {
            taken   = s_ready;
            s_ready = -1;
            s_held  = taken;           /* this also releases the frame held before */
        }

        FSP_CRITICAL_SECTION_EXIT;

        if (taken >= 0)
        {
            /* The CEU wrote this memory behind the back of the CPU cache. Drop what the cache holds
             * for it so that the application reads the new frame. */
            board_cache_invalidate(s_frame[taken], CAMERA_FRAME_BYTES);

            return s_frame[taken];
        }

        if ((uint32_t) (board_millis() - start) >= timeout_ms)
        {
            break;
        }
    }

    /* No frame. If that has lasted long, put the capture unit through a clean close and open. The time
     * stamp is set first, so that a restart that fails is tried again after the same time and not at
     * every call. */
    if ((uint32_t) (board_millis() - s_last_frame_ms) > CAMERA_STALL_MS)
    {
        s_armed         = false;
        s_last_frame_ms = board_millis();
        (void) R_CEU_Close(&g_ceu_ctrl);
        s_stats.restarts++;
        (void) capture_begin();
    }

    return NULL;
}

void camera_release (void)
{
    s_held = -1;
}

int camera_set_test_pattern (bool on)
{
    int result = BOARD_OK;

    if (!s_stats.present)
    {
        return BOARD_ERR_STATE;
    }

    if (on == s_stats.test_pattern)
    {
        return BOARD_OK;
    }

    for (uint32_t i = 0U; (i < TEST_PATTERN_REGS) && (BOARD_OK == result); i++)
    {
        if (on)
        {
            /* Remember the live image value so that it can be restored later. */
            result = reg_read(s_ov3640_test_pattern[i].reg, &s_pattern_saved[i]);
            if (BOARD_OK == result)
            {
                result = reg_write(s_ov3640_test_pattern[i].reg, s_ov3640_test_pattern[i].value);
            }
        }
        else
        {
            result = reg_write(s_ov3640_test_pattern[i].reg, s_pattern_saved[i]);
        }
    }

    if (BOARD_OK == result)
    {
        s_stats.test_pattern = on;
    }

    return result;
}

void camera_get_stats (camera_stats_t * stats)
{
    s_stats.frames      = s_frame_count;
    s_stats.errors      = s_faults;
    s_stats.sync_events = s_sync_events;
    s_stats.event_kinds = s_event_kinds;
    *stats = s_stats;
}

void camera_test_bar (int bar, uint8_t * y, uint8_t * cb, uint8_t * cr)
{
    int index = (bar < 0) ? 0 : ((bar > 7) ? 7 : bar);

    *y  = s_ov3640_bar_ycbcr[index][0];
    *cb = s_ov3640_bar_ycbcr[index][1];
    *cr = s_ov3640_bar_ycbcr[index][2];
}
