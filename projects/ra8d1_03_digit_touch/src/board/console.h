/*
 * console.h - serial console on SCI9, which the on-board J-Link exposes to the
 * PC as a virtual COM port (115200 baud, 8 data bits, no parity, 1 stop bit).
 *
 * Output is queued and sent from the UART interrupt, so printing never stalls
 * the frame loop. If the queue overflows, characters are dropped and counted.
 */
#ifndef BOARD_CONSOLE_H
#define BOARD_CONSOLE_H

#include <stdint.h>
#include "util/fmt.h"

void     console_init(void);
void     console_write(const char * data, uint32_t len);
void     console_puts(const char * text);
void     console_printf(const char * format, ...) FMT_PRINTF_LIKE(1, 2);

/* Next received character, or -1 if none is waiting. */
int      console_getc(void);

/* Waits until everything queued has left the UART, or until the timeout. */
void     console_flush(uint32_t timeout_ms);

/* Number of characters dropped because the queue was full. */
uint32_t console_dropped(void);

/* Polled output that works with interrupts off. For fault handlers only. */
void     console_panic_puts(const char * text);

#endif
