/* Checks that startup copied initialised data, cleared the rest, and that
 * serial output and exit status work. */
#include "board.h"

static volatile int initialised = 1234;
static volatile int zeroed[64];

int main(void)
{
    int ok = initialised == 1234;
    for (int i = 0; i < 64; i++)
        ok = ok && zeroed[i] == 0;
    board_puts(ok ? "PASS boot\n" : "FAIL boot\n");
    return ok ? 0 : 1;
}
