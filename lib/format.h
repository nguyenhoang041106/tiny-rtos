/* Small printf-style formatting: %d %u %x %X %c %s %%, the '-' and '0'
 * flags, a field width and the 'l' length. Nothing else is supported. */
#ifndef FORMAT_H
#define FORMAT_H

#include <stdarg.h>
#include <stddef.h>

int fmt_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int fmt_snprintf(char *buf, size_t size, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#endif
