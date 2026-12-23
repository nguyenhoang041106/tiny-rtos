/* A one-line editor for a serial terminal, and word splitting. */
#ifndef LINE_H
#define LINE_H

#include <stdbool.h>
#include <stddef.h>

#define LINE_MAX_CHARS 80u

typedef struct {
    char text[LINE_MAX_CHARS + 1];
    size_t length;
    unsigned escape; /* inside a terminal escape sequence */
    bool after_cr;
} line_t;

void line_init(line_t *line);
/* Takes one input character. Returns the finished line when it ends it, valid
 * until the next call, else NULL. */
char *line_feed(line_t *line, char c);
/* Splits in place on spaces; returns the number of words, at most max. */
int line_split(char *text, char **words, int max);

#endif
