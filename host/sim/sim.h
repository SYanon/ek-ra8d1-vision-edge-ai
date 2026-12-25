/*
 * sim.h - controls of the host simulator
 *
 * The simulator implements the board interface (board.h, console.h, lcd.h,
 * touch.h, camera.h, i2c_bus.h) on a PC. Application code is compiled
 * unchanged against it. These extra functions let a test drive the inputs
 * and look at the outputs.
 */
#ifndef SIM_SIM_H
#define SIM_SIM_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    SIM_SCENE_MOTION = 0,              /* textured background with a moving bright disc        */
    SIM_SCENE_IMAGE,                   /* a gray image (see sim_camera_image) in the centre    */
    SIM_SCENE_FLAT                     /* uniform mid gray                                     */
} sim_scene_t;

void sim_reset(void);

/* Inputs. */
void sim_touch(bool down, int x, int y);
void sim_button_press(int button);
void sim_console_input(const char * text);
void sim_camera_present(bool present);
void sim_camera_scene(sim_scene_t scene);

/* Square gray image that SIM_SCENE_IMAGE scales into the centre 480 x 480 pixels of the camera frame. */
void sim_camera_image(const uint8_t * gray, int size);

/* Outputs. */
const uint16_t * sim_lcd_front(void);
int              sim_lcd_save_ppm(const char * path);
bool             sim_led_state(int led);
const char     * sim_console_output(void);
uint32_t         sim_present_count(void);

#endif
