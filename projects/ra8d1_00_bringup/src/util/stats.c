/*
 * stats.c - rate meter and smoothed durations, see stats.h
 */
#include "util/stats.h"

void rate_meter_event (rate_meter_t * m, uint32_t now_ms)
{
    m->count++;
    (void) rate_meter_update(m, now_ms);
}

uint32_t rate_meter_update (rate_meter_t * m, uint32_t now_ms)
{
    uint32_t elapsed = now_ms - m->window_start_ms;

    if (elapsed >= 1000U)
    {
        /* events per second times ten = count * 10000 / elapsed milliseconds */
        m->per_second_x10  = (uint32_t) (((uint64_t) m->count * 10000U) / elapsed);
        m->count           = 0U;
        m->window_start_ms = now_ms;
    }

    return m->per_second_x10;
}

void duration_add (duration_avg_t * d, uint32_t sample_us)
{
    d->last_us = sample_us;

    if (sample_us > d->max_us)
    {
        d->max_us = sample_us;
    }

    if (0U == d->average_us)
    {
        d->average_us = sample_us;
    }
    else
    {
        /* Signed step so that the average can also fall. */
        int32_t step = ((int32_t) sample_us - (int32_t) d->average_us) / 8;

        d->average_us = (uint32_t) ((int32_t) d->average_us + step);
    }
}
