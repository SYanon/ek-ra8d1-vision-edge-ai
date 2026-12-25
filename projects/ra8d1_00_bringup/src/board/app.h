/*
 * app.h - the two functions every application provides
 *
 * hal_entry.c on the target and main.c of the host simulator call them in the
 * same way, which is what lets the same application source run in both places.
 */
#ifndef BOARD_APP_H
#define BOARD_APP_H

/* Called once after the board services are up. */
void app_init(void);

/* Called again and again. One call handles one frame. */
void app_step(void);

#endif
