/*
 * test_fmt.c - checks util/fmt against the C library's snprintf
 */
#include <limits.h>
#include <stdint.h>

#include "test.h"
#include "util/fmt.h"

/* Formats the same arguments with both implementations and compares text and return value. */
#define SAME(...)                                                \
    do                                                           \
    {                                                            \
        char mine[128];                                          \
        char ref[128];                                           \
        int  n_mine = fmt_snprintf(mine, sizeof(mine), __VA_ARGS__); \
        int  n_ref  = snprintf(ref, sizeof(ref), __VA_ARGS__);   \
        CHECK_STR(mine, ref);                                    \
        CHECK_INT(n_mine, n_ref);                                \
    } while (0)

/* Formats without compile time checking, for the deliberately malformed strings below. */
static void format_unchecked (char * buf, size_t size, const char * format, ...)
{
    va_list ap;

    va_start(ap, format);
    (void) fmt_vsnprintf(buf, size, format, ap);
    va_end(ap);
}

TEST_MAIN_BEGIN("test_fmt")

SAME("plain text");
SAME("%d", 0);
SAME("%d %d", 12345, -12345);
SAME("%d", INT_MIN);
SAME("%d", INT_MAX);
SAME("%i|%5d|%-5d|%05d", 7, 42, 42, 42);
SAME("%+d %+d", 5, -5);
SAME("%5d|%-6d|%06d", -42, -42, -42);
SAME("%u %u", 0U, UINT_MAX);
SAME("%x %X %08x", 0xbeefU, 0xBEEFU, 0x1234U);
SAME("%ld %lu %lx", -123456789L, 4000000000UL, 0xdeadbeefUL);
SAME("%lld %llu", -1234567890123LL, 12345678901234567890ULL);
SAME("%zu", sizeof(int));
SAME("%c%c%c", 'a', 'b', 'c');
SAME("[%3c][%-3c]", 'x', 'y');
SAME("%s", "string");
SAME("[%10s][%-10s]", "right", "left");
SAME("[%.3s][%8.2s]", "truncate", "ab-cd");
SAME("%*d|%-*d|", 6, 12, 6, 12);
SAME("100%%");
SAME("%d.%02d ms", 12, 5);

/* Truncation: the result is cut but still terminated, and the return value is the full length. */
{
    char small[8];
    int  n = fmt_snprintf(small, sizeof(small), "%s", "0123456789");

    CHECK_STR(small, "0123456");
    CHECK_INT(n, 10);

    n = fmt_snprintf(small, 0, "abc");
    CHECK_INT(n, 3);

    n = fmt_snprintf(small, 1, "abc");
    CHECK_STR(small, "");
    CHECK_INT(n, 3);
}

/* Things the C library treats differently on purpose. */
{
    char text[32];

    fmt_snprintf(text, sizeof(text), "%s", (const char *) 0);
    CHECK_STR(text, "(null)");

    format_unchecked(text, sizeof(text), "%q");
    CHECK_STR(text, "%q");

    format_unchecked(text, sizeof(text), "end%");
    CHECK_STR(text, "end");
}

TEST_MAIN_END
