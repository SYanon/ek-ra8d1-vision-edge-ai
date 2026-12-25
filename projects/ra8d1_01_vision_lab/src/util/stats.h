/*
 * stats.h - small helpers for on-screen measurements
 */
#ifndef UTIL_STATS_H
#define UTIL_STATS_H

#include <stdint.h>

/* Counts events and turns them into a rate once per second. */
typedef struct
{
    uint32_t window_start_ms;
    uint32_t count;
    uint32_t per_second_x10;           /* last result, for example 153 = 15.3 per second */
} rate_meter_t;

void     rate_meter_event(rate_meter_t * m, uint32_t now_ms);

/* Call regularly even without events so that the rate drops to zero when they stop. */
uint32_t rate_meter_update(rate_meter_t * m, uint32_t now_ms);

/* Smoothed duration: each new sample moves the average by 1/8 of the difference. */
typedef struct
{
    uint32_t average_us;
    uint32_t last_us;
    uint32_t max_us;
} duration_avg_t;

void duration_add(duration_avg_t * d, uint32_t sample_us);

#endif
