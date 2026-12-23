#include "format.h"

#include <stdbool.h>
#include <string.h>

struct out {
    char *buf;
    size_t size;
    size_t used; /* characters that would have been written */
};

static void put(struct out *o, char c)
{
    if (o->used + 1 < o->size)
        o->buf[o->used] = c;
    o->used++;
}

/* Writes text padded to width. A zero pad goes between the sign and the
 * digits, which is what printf does. */
static void put_field(struct out *o, const char *sign, const char *text,
                      size_t len, int width, bool left, bool zero)
{
    int pad = width - (int)(len + strlen(sign));
    if (!left && !zero)
        while (pad-- > 0)
            put(o, ' ');
    while (*sign)
        put(o, *sign++);
    if (!left && zero)
        while (pad-- > 0)
            put(o, '0');
    for (size_t i = 0; i < len; i++)
        put(o, text[i]);
    while (pad-- > 0)
        put(o, ' ');
}

static size_t to_digits(char *end, unsigned long v, unsigned base,
                        const char *digits)
{
    size_t n = 0;
    do {
        *--end = digits[v % base];
        v /= base;
        n++;
    } while (v != 0);
    return n;
}

int fmt_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
    struct out o = { buf, size, 0 };

    while (*fmt) {
        if (*fmt != '%') {
            put(&o, *fmt++);
            continue;
        }
        fmt++;

        bool left = false, zero = false, is_long = false;
        int width = 0;
        for (; *fmt == '-' || *fmt == '0'; fmt++) {
            if (*fmt == '-')
                left = true;
            else
                zero = true;
        }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');
        if (*fmt == 'l') {
            is_long = true;
            fmt++;
        }

        char tmp[24];
        char *end = tmp + sizeof tmp;
        size_t n;

        switch (*fmt) {
        case 'd': {
            long v = is_long ? va_arg(ap, long) : va_arg(ap, int);
            /* Negate as unsigned so the most negative value is safe. */
            unsigned long mag = v < 0 ? 0ul - (unsigned long)v
                                      : (unsigned long)v;
            n = to_digits(end, mag, 10, "0123456789");
            put_field(&o, v < 0 ? "-" : "", end - n, n, width, left, zero);
            break;
        }
        case 'u':
        case 'x':
        case 'X': {
            unsigned long v = is_long ? va_arg(ap, unsigned long)
                                      : va_arg(ap, unsigned);
            n = to_digits(end, v, *fmt == 'u' ? 10 : 16,
                          *fmt == 'X' ? "0123456789ABCDEF"
                                      : "0123456789abcdef");
            put_field(&o, "", end - n, n, width, left, zero);
            break;
        }
        case 'c': {
            char c = (char)va_arg(ap, int);
            put_field(&o, "", &c, 1, width, left, false);
            break;
        }
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (s == NULL)
                s = "(null)";
            put_field(&o, "", s, strlen(s), width, left, false);
            break;
        }
        case '%':
            put(&o, '%');
            break;
        default: /* unknown: show it rather than lose it */
            put(&o, '%');
            if (*fmt)
                put(&o, *fmt);
            break;
        }
        if (*fmt)
            fmt++;
    }

    if (size > 0)
        buf[o.used < size ? o.used : size - 1] = '\0';
    return (int)o.used;
}

int fmt_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = fmt_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
