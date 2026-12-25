/*
 * lcd.h - 4.5 inch 480 x 854 MIPI LCD of the EK-RA8D1 kit (ILI9806E controller)
 *
 * The GLCDC reads one RGB565 layer from SDRAM and feeds the MIPI DSI host.
 * Two frame buffers are used: the application draws into the back buffer and
 * lcd_present() swaps the two at the next vertical blanking, so the panel
 * never shows a half drawn frame.
 */
#ifndef BOARD_LCD_H
#define BOARD_LCD_H

#include <stdbool.h>
#include <stdint.h>

#define LCD_WIDTH     (480)
#define LCD_HEIGHT    (854)

/* Starts the display. BOARD_OK means that the display controller is running and frames go out. */
int        lcd_init(void);

/* BOARD_OK if the panel confirmed every set-up command during lcd_init(), otherwise the first problem.
 * The picture can be right even then, so this is a matter for the diagnostics and not a reason to stop. */
int        lcd_setup_result(void);

/* The buffer to draw into: LCD_WIDTH * LCD_HEIGHT pixels, RGB565, row by row. */
uint16_t * lcd_back_buffer(void);

/* The buffer on the panel right now. */
uint16_t * lcd_front_buffer(void);

/* Shows the back buffer. Returns after the swap, which is up to one frame
 * later. After the call the old front buffer is the new back buffer, so its
 * content is two frames old. */
void       lcd_present(void);

/* Counts vertical blanking periods since lcd_init(). */
uint32_t   lcd_vsync_count(void);
void       lcd_wait_vsync(void);
void       lcd_backlight(bool on);

/* Counters of the MIPI DSI link, for the diagnostics screen. */
uint32_t   lcd_dsi_error_count(void);

#endif
