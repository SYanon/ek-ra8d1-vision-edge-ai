/*
 * memtest.c - RAM tests, see memtest.h
 */
#include "util/memtest.h"

/* Index to pattern. Multiplying by an odd constant is a one-to-one mapping on 32 bit numbers, so no two
 * words of a test hold the same value. */
static inline uint32_t pattern (uint32_t index, uint32_t seed)
{
    return (index * 2654435761U) ^ seed;
}

void memtest_fill (uint32_t * base, uint32_t words, uint32_t seed)
{
    for (uint32_t i = 0U; i < words; i++)
    {
        base[i] = pattern(i, seed);
    }
}

uint32_t memtest_verify (const uint32_t * base, uint32_t words, uint32_t seed, uint32_t * first_bad)
{
    uint32_t errors = 0U;

    for (uint32_t i = 0U; i < words; i++)
    {
        if (base[i] != pattern(i, seed))
        {
            if ((0U == errors) && (0 != first_bad))
            {
                *first_bad = i;
            }

            errors++;
        }
    }

    return errors;
}

#define ADDRESS_VALUE(bit)    (0xA5000000U | ((uint32_t) (bit) * 0x00010101U))

void memtest_address_write (uint32_t * base, uint32_t bytes)
{
    base[0] = ADDRESS_VALUE(0U);

    for (uint32_t bit = 2U; (bit < 32U) && ((1UL << bit) < bytes); bit++)
    {
        base[(1UL << bit) / 4U] = ADDRESS_VALUE(bit);
    }
}

uint32_t memtest_address_check (const uint32_t * base, uint32_t bytes)
{
    uint32_t bad = (ADDRESS_VALUE(0U) != base[0]) ? 1U : 0U;

    for (uint32_t bit = 2U; (bit < 32U) && ((1UL << bit) < bytes); bit++)
    {
        if (ADDRESS_VALUE(bit) != base[(1UL << bit) / 4U])
        {
            bad |= 1UL << bit;
        }
    }

    return bad;
}
