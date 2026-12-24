#include "line.h"

enum { ESCAPE_NONE, ESCAPE_STARTED, ESCAPE_CSI, ESCAPE_SS3 };

void line_init(line_t *line)
{
    line->length = 0;
    line->escape = 0;
    line->after_cr = false;
}

/* Arrow and function keys arrive as ESC '[' parameters final, or ESC 'O'
 * final. Returns false for a character that is not part of such a sequence,
 * so that it is treated as ordinary typing: a lone Esc loses nothing. */
static bool in_escape_sequence(line_t *line, char c)
{
    unsigned state = line->escape;
    line->escape = ESCAPE_NONE;

    switch (state) {
    case ESCAPE_STARTED:
        if (c == '[')
            line->escape = ESCAPE_CSI;
        else if (c == 'O')
            line->escape = ESCAPE_SS3;
        else
            return false;
        return true;
    case ESCAPE_CSI:
        if (c >= ' ' && c < '@') { /* parameter */
            line->escape = ESCAPE_CSI;
            return true;
        }
        /* fall through */
    default: /* the final character */
        return c >= '@' && c <= '~';
    }
}

char *line_feed(line_t *line, char c)
{
    bool after_cr = line->after_cr;
    line->after_cr = c == '\r';

    if (line->escape && in_escape_sequence(line, c))
        return NULL;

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
        line->escape = ESCAPE_STARTED;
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
