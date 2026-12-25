/*
 * fmt.h - small printf style formatter
 *
 * The C library printf of newlib-nano pulls in a heap and a lot of code. This
 * formatter needs neither, behaves the same on the target and on the host and
 * is covered by host unit tests.
 *
 * Supported: %d %i %u %x %X %c %s %p %%, the flags '-' '0' '+', a field width
 * (number or '*'), a precision for %s, and the length modifiers l, ll and z.
 * Floating point is not supported on purpose. Print fixed point values as
 * "%d.%02d" instead.
 */
#ifndef UTIL_FMT_H
#define UTIL_FMT_H

#include <stdarg.h>
#include <stddef.h>

#if defined(__GNUC__)
 #define FMT_PRINTF_LIKE(a, b)    __attribute__((format(printf, a, b)))
#else
 #define FMT_PRINTF_LIKE(a, b)
#endif

/* Both functions always terminate the buffer (when size > 0) and return the
 * number of characters the complete text needs, like snprintf. */
int fmt_vsnprintf(char * buf, size_t size, const char * format, va_list ap);
int fmt_snprintf(char * buf, size_t size, const char * format, ...) FMT_PRINTF_LIKE(3, 4);

#endif
