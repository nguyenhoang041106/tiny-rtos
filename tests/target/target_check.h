/* Checks for the firmware tests: report failures on the serial port and end
 * QEMU with a status that says whether all of them held. */
#ifndef TARGET_CHECK_H
#define TARGET_CHECK_H

#include <stdint.h>

#include "board.h"
#include "format.h"
#include "rtos.h"

static int failures;

static inline void say(const char *fmt, ...)
    __attribute__((format(printf, 1, 2)));
static inline void say(const char *fmt, ...)
{
    char line[128];
    va_list ap;
    va_start(ap, fmt);
    fmt_vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    uint32_t key = rtos_critical_enter();
    board_puts(line);
    rtos_critical_exit(key);
}

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            failures++;                                                      \
            say("FAIL line %d: %s\n", __LINE__, #cond);                      \
        }                                                                    \
    } while (0)

__attribute__((noreturn)) static inline void finish(const char *name)
{
    say("%s %s\n", failures ? "FAIL" : "PASS", name);
    board_exit(failures ? 1 : 0);
}

#endif
