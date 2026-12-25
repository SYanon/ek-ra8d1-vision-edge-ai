/*
 * memtest.h - RAM tests for the bring-up project
 *
 * Both tests come in two halves (write, then check) so that the caller can
 * do something in between, for example switch the data cache off or flush
 * it. With the cache on, a read straight after a write is answered by the
 * cache and says nothing about the memory chip.
 */
#ifndef UTIL_MEMTEST_H
#define UTIL_MEMTEST_H

#include <stdint.h>

/* Pattern test: every word gets a value that depends on its index, so stuck bits and words that share a
 * memory cell (address aliasing) both show up. */
void     memtest_fill(uint32_t * base, uint32_t words, uint32_t seed);

/* Returns the number of wrong words. first_bad receives the index of the first one (if any). */
uint32_t memtest_verify(const uint32_t * base, uint32_t words, uint32_t seed, uint32_t * first_bad);

/* Address line test: writes a different value at offset 0 and at every power of two offset (4, 8, 16, ...
 * bytes) below "bytes". If an address line is stuck or two are shorted, two of these locations are the same
 * cell and one value overwrites another. */
void     memtest_address_write(uint32_t * base, uint32_t bytes);

/* Returns 0 if all values survived, otherwise a mask with bit n set when the word at offset 2^n is wrong
 * (bit 0 stands for offset 0). */
uint32_t memtest_address_check(const uint32_t * base, uint32_t bytes);

#endif
