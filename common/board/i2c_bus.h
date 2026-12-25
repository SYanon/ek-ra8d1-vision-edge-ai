/*
 * i2c_bus.h - blocking access to the I2C bus (IIC channel 1, 400 kHz) that the
 * camera and the touch controller share.
 *
 * All calls must come from the main loop, never from an interrupt.
 */
#ifndef BOARD_I2C_BUS_H
#define BOARD_I2C_BUS_H

#include <stdbool.h>
#include <stdint.h>

int  i2c_bus_init(void);
int  i2c_bus_write(uint8_t addr, const uint8_t * data, uint32_t len);
int  i2c_bus_read(uint8_t addr, uint8_t * data, uint32_t len);

/* Write, repeated start, read. */
int  i2c_bus_write_read(uint8_t addr, const uint8_t * wdata, uint32_t wlen, uint8_t * rdata, uint32_t rlen);

/* True if a device acknowledges the address. */
bool i2c_bus_probe(uint8_t addr);

#endif
