/*
 * board.c - time base, LEDs, buttons, cache control and error handling
 */
#include "hal_data.h"

#include "board/board.h"
#include "board/console.h"
#include "util/fmt.h"

#define LED_COUNT            (3U)
#define BUTTON_COUNT         (2U)
#define BUTTON_CONFIRM_MS    (20U)     /* the level is checked this long after the edge */

/* S1 is wired to P009 (IRQ13) and S2 to P008 (IRQ12). Both read low when pressed. */
#define BUTTON_S1_PIN        BSP_IO_PORT_00_PIN_09
#define BUTTON_S2_PIN        BSP_IO_PORT_00_PIN_08
#define BUTTON_S1_IRQ        (13U)

/* The 64 MB SDRAM of the EK-RA8D1 is mapped at chip select 4 of the external bus. */
#define SDRAM_BASE           (0x68000000U)
#define SDRAM_HALF_BYTES     (32U * 1024U * 1024U)

/* A word in the lower half that no buffer of the firmware reaches (they end below 8 MB). */
#define SDRAM_PROBE_OFFSET   (16U * 1024U * 1024U)

void SysTick_Handler(void);

static const bsp_io_port_pin_t s_button_pin[BUTTON_COUNT] =
{
    BUTTON_S1_PIN,
    BUTTON_S2_PIN
};

static const bsp_io_port_pin_t s_led_pin[LED_COUNT] =
{
    BSP_IO_PORT_06_PIN_00,             /* LED1 blue  */
    BSP_IO_PORT_04_PIN_14,             /* LED2 green */
    BSP_IO_PORT_01_PIN_07              /* LED3 red   */
};

static volatile uint32_t s_ms;                         /* milliseconds since board_init()   */
static uint32_t          s_ticks_per_ms;               /* SysTick reload value plus one     */
static bool              s_led_state[LED_COUNT];
static volatile uint8_t  s_button_wait[BUTTON_COUNT];  /* milliseconds until the level check, 0 = idle */
static volatile bool     s_button_event[BUTTON_COUNT]; /* confirmed press, cleared when read          */
static int               s_driver_error;

/*******************************************************************************************************************
 * Time base
 ******************************************************************************************************************/

/* 1 ms tick. It also finishes the button debounce that the edge interrupt starts. */
void SysTick_Handler (void)
{
    s_ms++;

    for (uint32_t i = 0U; i < BUTTON_COUNT; i++)
    {
        uint8_t wait = s_button_wait[i];

        if (wait > 0U)
        {
            wait--;
            s_button_wait[i] = wait;

            /* Still low after the bounce time: a real press. A bounce on release reads high here. */
            if ((0U == wait) && (0U == R_BSP_PinRead(s_button_pin[i])))
            {
                s_button_event[i] = true;
            }
        }
    }
}

uint32_t board_millis (void)
{
    return s_ms;
}

uint32_t board_micros (void)
{
    FSP_CRITICAL_SECTION_DEFINE;
    FSP_CRITICAL_SECTION_ENTER;

    /* Read the millisecond count and the SysTick down counter as one consistent pair. If the counter
     * wrapped while the tick interrupt was held off, the pending flag is set: take the counter again
     * (now certainly after the wrap) and add the millisecond the interrupt has not counted yet. */
    uint32_t ms    = s_ms;
    uint32_t ticks = SysTick->VAL;

    if (0U != (SCB->ICSR & SCB_ICSR_PENDSTSET_Msk))
    {
        ticks = SysTick->VAL;
        ms++;
    }

    FSP_CRITICAL_SECTION_EXIT;

    uint32_t elapsed = (s_ticks_per_ms - 1U) - ticks; /* ticks into the current millisecond */

    return (ms * 1000U) + ((elapsed * 1000U) / s_ticks_per_ms);
}

/* Waits at least ms milliseconds. The first tick can arrive right after the call, so one tick more
 * than ms is awaited and the real time lies between ms and ms + 1 milliseconds. */
void board_delay_ms (uint32_t ms)
{
    uint32_t start = s_ms;

    while ((uint32_t) (s_ms - start) <= ms)
    {
        /* wait for the tick interrupt */
    }
}

void board_delay_us (uint32_t us)
{
    R_BSP_SoftwareDelay(us, BSP_DELAY_UNITS_MICROSECONDS);
}

uint32_t board_cpu_hz (void)
{
    return SystemCoreClock;
}

/*******************************************************************************************************************
 * LEDs and buttons
 ******************************************************************************************************************/

void board_led (board_led_t led, bool on)
{
    if ((uint32_t) led < LED_COUNT)
    {
        s_led_state[led] = on;
        R_IOPORT_PinWrite(&g_ioport_ctrl, s_led_pin[led], on ? BSP_IO_LEVEL_HIGH : BSP_IO_LEVEL_LOW);
    }
}

void board_led_toggle (board_led_t led)
{
    if ((uint32_t) led < LED_COUNT)
    {
        board_led(led, !s_led_state[led]);
    }
}

/* Called by the FSP from the IRQ12 and IRQ13 interrupts on a falling edge. A mechanical switch bounces for a
 * few milliseconds, so the edge only starts a timer. SysTick_Handler() looks at the pin when it expires. */
void board_button_callback (external_irq_callback_args_t * p_args)
{
    uint32_t index = (BUTTON_S1_IRQ == p_args->channel) ? 0U : 1U;

    s_button_wait[index] = BUTTON_CONFIRM_MS;
}

bool board_button_pressed (board_button_t button)
{
    bool pressed = false;

    if ((uint32_t) button < BUTTON_COUNT)
    {
        FSP_CRITICAL_SECTION_DEFINE;
        FSP_CRITICAL_SECTION_ENTER;
        pressed                = s_button_event[button];
        s_button_event[button] = false;
        FSP_CRITICAL_SECTION_EXIT;
    }

    return pressed;
}

bool board_button_down (board_button_t button)
{
    return ((uint32_t) button < BUTTON_COUNT) && (0U == R_BSP_PinRead(s_button_pin[button]));
}

/*******************************************************************************************************************
 * Data cache
 ******************************************************************************************************************/

bool board_dcache_enabled (void)
{
    return 0U != (SCB->CCR & SCB_CCR_DC_Msk);
}

void board_dcache_set (bool on)
{
    if (on && !board_dcache_enabled())
    {
        SCB_EnableDCache();
    }
    else if (!on && board_dcache_enabled())
    {
        SCB_DisableDCache();
    }
    else
    {
        /* Already in the requested state. */
    }
}

void board_cache_clean (const void * addr, uint32_t bytes)
{
    if (board_dcache_enabled())
    {
        SCB_CleanDCache_by_Addr((volatile void *) (uintptr_t) addr, (int32_t) bytes);
    }
}

void board_cache_invalidate (const void * addr, uint32_t bytes)
{
    if (board_dcache_enabled())
    {
        SCB_InvalidateDCache_by_Addr((volatile void *) (uintptr_t) addr, (int32_t) bytes);
    }
}

/*******************************************************************************************************************
 * Memory and version information
 ******************************************************************************************************************/

const char * board_fsp_version (void)
{
    static char        text[16];
    fsp_pack_version_t version;

    R_FSP_VersionGet(&version);
    (void) fmt_snprintf(text, sizeof(text), "%u.%u.%u", (unsigned) version.version_id_b.major,
                        (unsigned) version.version_id_b.minor, (unsigned) version.version_id_b.patch);

    return text;
}

uint32_t * board_scratch_memory (uint32_t * bytes)
{
    *bytes = SDRAM_HALF_BYTES;

    return (uint32_t *) (SDRAM_BASE + SDRAM_HALF_BYTES);
}

bool board_sdram_halves_distinct (void)
{
    volatile uint32_t * p_low  = (volatile uint32_t *) (SDRAM_BASE + SDRAM_PROBE_OFFSET);
    volatile uint32_t * p_high = (volatile uint32_t *) (SDRAM_BASE + SDRAM_HALF_BYTES + SDRAM_PROBE_OFFSET);
    bool                cache  = board_dcache_enabled();

    /* The data cache would answer the read-back by itself, so switch it off for the probe. */
    board_dcache_set(false);

    uint32_t save_low  = *p_low;
    uint32_t save_high = *p_high;

    *p_low  = 0x13579BDFU;
    *p_high = 0x2468ACE0U;

    bool distinct = (0x13579BDFU == *p_low) && (0x2468ACE0U == *p_high);

    *p_low  = save_low;
    *p_high = save_high;

    board_dcache_set(cache);

    return distinct;
}

/*******************************************************************************************************************
 * Errors
 ******************************************************************************************************************/

int board_driver_error (void)
{
    return s_driver_error;
}

void board_set_driver_error (int fsp_err)
{
    s_driver_error = fsp_err;
}

const char * board_error_text (int board_err)
{
    switch (board_err)
    {
        case BOARD_OK:
        {
            return "ok";
        }

        case BOARD_ERR_TIMEOUT:
        {
            return "timeout";
        }

        case BOARD_ERR_NACK:
        {
            return "no answer on I2C";
        }

        case BOARD_ERR_DRIVER:
        {
            return "driver call failed";
        }

        case BOARD_ERR_ID:
        {
            return "unexpected device id";
        }

        case BOARD_ERR_VERIFY:
        {
            return "read back mismatch";
        }

        case BOARD_ERR_STATE:
        {
            return "wrong state";
        }

        default:
        {
            return "unknown error";
        }
    }
}

void board_fatal (const char * what, int code)
{
    console_printf("\nFATAL %s (code %d, driver error %d)\n", what, code, s_driver_error);
    console_flush(200U);

    for (uint32_t i = 0U; i < LED_COUNT; i++)
    {
        board_led((board_led_t) i, false);
    }

    /* Fast red blink: something is wrong and the console says what. */
    while (1)
    {
        board_led_toggle(BOARD_LED_RED);
        R_BSP_SoftwareDelay(100U, BSP_DELAY_UNITS_MILLISECONDS);
    }
}

/*******************************************************************************************************************
 * Start-up
 ******************************************************************************************************************/

void board_init (void)
{
    /* 1 ms tick from the CPU clock. SysTick_Config() gives the tick the lowest interrupt priority. */
    s_ticks_per_ms = SystemCoreClock / 1000U;
    SysTick_Config(s_ticks_per_ms);

    console_init();

    fsp_err_t err = R_ICU_ExternalIrqOpen(&g_sw1_irq_ctrl, &g_sw1_irq_cfg);
    if (FSP_SUCCESS == err)
    {
        err = R_ICU_ExternalIrqEnable(&g_sw1_irq_ctrl);
    }

    if (FSP_SUCCESS == err)
    {
        err = R_ICU_ExternalIrqOpen(&g_sw2_irq_ctrl, &g_sw2_irq_cfg);
    }

    if (FSP_SUCCESS == err)
    {
        err = R_ICU_ExternalIrqEnable(&g_sw2_irq_ctrl);
    }

    if (FSP_SUCCESS != err)
    {
        /* Buttons are a convenience. Keep going, the console and the touch screen still work. */
        board_set_driver_error((int) err);
        console_printf("board: button interrupt setup failed (%d)\n", (int) err);
    }
}
