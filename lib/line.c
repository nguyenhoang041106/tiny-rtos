#include "line.h"

void line_init(line_t *line)
{
    line->length = 0;
    line->escape = 0;
    line->after_cr = false;
}

char *line_feed(line_t *line, char c)
{
    bool after_cr = line->after_cr;
    line->after_cr = c == '\r';

    if (line->escape) {
        /* ESC, then '[', then parameters up to a letter or '~'. */
        if (line->escape == 1)
            line->escape = c == '[' ? 2 : 0;
        else if ((c >= '@' && c <= '~'))
            line->escape = 0;
        return NULL;
    }

    switch (c) {
    case '\n':
        if (after_cr)
            return NULL;
        /* fall through */
    case '\r':
        line->text[line->length] = '\0';
        line->length = 0;
        return line->text;
    case 0x1b:
        line->escape = 1;
        break;
    case '\b':
    case 0x7f:
        if (line->length > 0)
            line->length--;
        break;
    case 0x03: /* Ctrl-C */
    case 0x15: /* Ctrl-U */
        line->length = 0;
        break;
    default:
        if (c == '\t')
            c = ' ';
        if (c >= ' ' && c < 0x7f && line->length < LINE_MAX_CHARS)
            line->text[line->length++] = c;
        break;
    }
    return NULL;
}

int line_split(char *text, char **words, int max)
{
    int n = 0;
    while (n < max) {
        while (*text == ' ')
            text++;
        if (!*text)
            break;
        words[n++] = text;
        while (*text && *text != ' ')
            text++;
        if (*text)
            *text++ = '\0';
    }
    return n;
}
