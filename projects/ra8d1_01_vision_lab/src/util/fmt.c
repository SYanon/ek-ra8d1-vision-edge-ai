/*
 * fmt.c - small printf style formatter, see fmt.h
 */
#include "util/fmt.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    char * buf;
    size_t size;
    size_t pos;
} fmt_out_t;

static void out_char (fmt_out_t * o, char c)
{
    if ((o->pos + 1U) < o->size)
    {
        o->buf[o->pos] = c;
    }

    o->pos++;
}

static void out_pad (fmt_out_t * o, char c, int count)
{
    while (count-- > 0)
    {
        out_char(o, c);
    }
}

/* Prints an unsigned number with optional sign, zero padding and alignment. */
static void out_number (fmt_out_t * o, unsigned long long value, unsigned base, bool upper, char sign, int width,
                        bool left, bool zero)
{
    char         digits[24];
    int          len = 0;
    const char * set = upper ? "0123456789ABCDEF" : "0123456789abcdef";

    do
    {
        digits[len++] = set[value % base];
        value        /= base;
    } while ((value != 0U) && (len < (int) sizeof(digits)));

    int total = len + ((sign != '\0') ? 1 : 0);
    int pad   = (width > total) ? (width - total) : 0;

    if (!left && !zero)
    {
        out_pad(o, ' ', pad);
    }

    if (sign != '\0')
    {
        out_char(o, sign);
    }

    if (!left && zero)
    {
        out_pad(o, '0', pad);
    }

    while (len > 0)
    {
        out_char(o, digits[--len]);
    }

    if (left)
    {
        out_pad(o, ' ', pad);
    }
}

int fmt_vsnprintf (char * buf, size_t size, const char * format, va_list ap)
{
    fmt_out_t o = {buf, size, 0U};

    for (const char * p = format; *p != '\0'; p++)
    {
        if (*p != '%')
        {
            out_char(&o, *p);
            continue;
        }

        p++;

        bool left      = false;
        bool zero      = false;
        bool plus      = false;
        int  width     = 0;
        int  precision = -1;
        int  longs     = 0;

        for ( ; ; p++)
        {
            if (*p == '-')
            {
                left = true;
            }
            else if (*p == '0')
            {
                zero = true;
            }
            else if (*p == '+')
            {
                plus = true;
            }
            else if (*p != ' ')
            {
                break;
            }
            else
            {
                /* space flag is accepted and ignored */
            }
        }

        if (*p == '*')
        {
            width = va_arg(ap, int);
            if (width < 0)
            {
                left  = true;
                width = -width;
            }

            p++;
        }
        else
        {
            while ((*p >= '0') && (*p <= '9'))
            {
                width = (width * 10) + (*p - '0');
                p++;
            }
        }

        if (*p == '.')
        {
            p++;
            precision = 0;
            if (*p == '*')
            {
                precision = va_arg(ap, int);
                p++;
            }
            else
            {
                while ((*p >= '0') && (*p <= '9'))
                {
                    precision = (precision * 10) + (*p - '0');
                    p++;
                }
            }
        }

        while ((*p == 'l') || (*p == 'h') || (*p == 'z'))
        {
            if (*p == 'l')
            {
                longs++;
            }
            else if (*p == 'z')
            {
                longs = (sizeof(size_t) > sizeof(unsigned int)) ? 1 : 0;
            }
            else
            {
                /* h and hh: the argument is promoted to int anyway */
            }

            p++;
        }

        switch (*p)
        {
            case 'd':
            case 'i':
            {
                long long v;
                if (longs >= 2)
                {
                    v = va_arg(ap, long long);
                }
                else if (longs == 1)
                {
                    v = va_arg(ap, long);
                }
                else
                {
                    v = va_arg(ap, int);
                }

                char               sign = (v < 0) ? '-' : (plus ? '+' : '\0');
                unsigned long long mag  = (v < 0) ? (0ULL - (unsigned long long) v) : (unsigned long long) v;
                out_number(&o, mag, 10U, false, sign, width, left, zero);
                break;
            }

            case 'u':
            case 'x':
            case 'X':
            {
                unsigned long long v;
                if (longs >= 2)
                {
                    v = va_arg(ap, unsigned long long);
                }
                else if (longs == 1)
                {
                    v = va_arg(ap, unsigned long);
                }
                else
                {
                    v = va_arg(ap, unsigned int);
                }

                out_number(&o, v, (*p == 'u') ? 10U : 16U, (*p == 'X'), '\0', width, left, zero);
                break;
            }

            case 'p':
            {
                uintptr_t v = (uintptr_t) va_arg(ap, void *);
                out_char(&o, '0');
                out_char(&o, 'x');
                out_number(&o, (unsigned long long) v, 16U, false, '\0', (int) (2U * sizeof(void *)), false, true);
                break;
            }

            case 'c':
            {
                char c = (char) va_arg(ap, int);
                if (!left)
                {
                    out_pad(&o, ' ', width - 1);
                }

                out_char(&o, c);
                if (left)
                {
                    out_pad(&o, ' ', width - 1);
                }

                break;
            }

            case 's':
            {
                const char * s = va_arg(ap, const char *);
                if (s == NULL)
                {
                    s = "(null)";
                }

                int len = 0;
                while ((s[len] != '\0') && ((precision < 0) || (len < precision)))
                {
                    len++;
                }

                if (!left)
                {
                    out_pad(&o, ' ', width - len);
                }

                for (int i = 0; i < len; i++)
                {
                    out_char(&o, s[i]);
                }

                if (left)
                {
                    out_pad(&o, ' ', width - len);
                }

                break;
            }

            case '%':
            {
                out_char(&o, '%');
                break;
            }

            case '\0':
            {
                /* A lone '%' at the end of the format string. */
                p--;
                break;
            }

            default:
            {
                /* Unknown conversion: show it instead of guessing. */
                out_char(&o, '%');
                out_char(&o, *p);
                break;
            }
        }
    }

    if (size > 0U)
    {
        buf[(o.pos < size) ? o.pos : (size - 1U)] = '\0';
    }

    return (int) o.pos;
}

int fmt_snprintf (char * buf, size_t size, const char * format, ...)
{
    va_list ap;
    va_start(ap, format);
    int n = fmt_vsnprintf(buf, size, format, ap);
    va_end(ap);

    return n;
}
