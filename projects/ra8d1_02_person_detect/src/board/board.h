/*
 * board.h - EK-RA8D1 board services used by every application
 *
 * This header is free of FSP types on purpose. The same interface is
 * implemented twice: by board.c for the real board and by the host simulator
 * in host/sim, so application code runs unchanged on a PC.
 */
#ifndef BOARD_BOARD_H
#define BOARD_BOARD_H

#include <stdbool.h>
#include <stdint.h>

/* Result codes of the board layer. Zero is success, negative is failure. */
#define BOARD_OK             (0)
#define BOARD_ERR_TIMEOUT    (-1)      /* no answer in time                              */
#define BOARD_ERR_NACK       (-2)      /* the I2C device did not acknowledge             */
#define BOARD_ERR_DRIVER     (-3)      /* an FSP driver call failed                      */
#define BOARD_ERR_ID         (-4)      /* a device answered with an unexpected identity  */
#define BOARD_ERR_VERIFY     (-5)      /* data read back differs from data written       */
#define BOARD_ERR_STATE      (-6)      /* call not valid in the current state            */

typedef enum
{
    BOARD_LED_BLUE  = 0,               /* LED1 */
    BOARD_LED_GREEN = 1,               /* LED2 */
    BOARD_LED_RED   = 2                /* LED3 */
} board_led_t;

typedef enum
{
    BOARD_BUTTON_S1 = 0,
    BOARD_BUTTON_S2 = 1
} board_button_t;

/* Large buffers live in the 64 MB SDRAM. The section is not zeroed at start-up. */
#if defined(HOST_BUILD)
 #define BOARD_SDRAM_NOINIT
#else
 #define BOARD_SDRAM_NOINIT    __attribute__((section(".sdram_noinit"), aligned(64)))
#endif

/* Starts the 1 ms time base, the console, the LEDs and the buttons. */
void board_init(void);

/* Time since board_init(). The microsecond clock is read from the SysTick
 * counter, so it resolves a few CPU cycles. Both wrap around silently. */
uint32_t board_millis(void);
uint32_t board_micros(void);
void     board_delay_ms(uint32_t ms);
void     board_delay_us(uint32_t us);
uint32_t board_cpu_hz(void);

void board_led(board_led_t led, bool on);
void board_led_toggle(board_led_t led);

/* True once for every press (edge, debounced). */
bool board_button_pressed(board_button_t button);

/* True while the button is held down. */
bool board_button_down(board_button_t button);

/* Data cache control. The frame buffers and camera buffers are shared with
 * hardware that does not see the CPU cache:
 *   board_cache_clean()      before hardware reads memory the CPU wrote
 *   board_cache_invalidate() before the CPU reads memory hardware wrote    */
bool board_dcache_enabled(void);
void board_dcache_set(bool on);
void board_cache_clean(const void * addr, uint32_t bytes);
void board_cache_invalidate(const void * addr, uint32_t bytes);

/* Version of the Renesas FSP the firmware was built with, for example "6.3.0". */
const char * board_fsp_version(void);

/* A part of the SDRAM that the firmware itself never uses (the upper 32 MB of the 64 MB chip). The bring-up
 * project runs its memory tests and benchmarks there. */
uint32_t * board_scratch_memory(uint32_t * bytes);

/* True if the lower and the upper 32 MB of the SDRAM are different memory. False means that the upper half
 * mirrors the lower half, which points to a wrong SDRAM address setting in the BSP properties. */
bool board_sdram_halves_distinct(void);

/* The FSP error code of the most recent failed driver call (0 if none). */
int          board_driver_error(void);
void         board_set_driver_error(int fsp_err);
const char * board_error_text(int board_err);

/* Prints the message, turns the red LED on and stops. */
void board_fatal(const char * what, int code);

#endif
