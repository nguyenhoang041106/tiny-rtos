/* The serial terminal, shared by tasks. */
#ifndef CONSOLE_H
#define CONSOLE_H

void console_init(void);
void console_printf(const char *fmt, ...)
    __attribute__((format(printf, 1, 2)));
/* Waits for the next character typed. */
char console_getc(void);

#endif
