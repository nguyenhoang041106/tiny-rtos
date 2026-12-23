/* A broken kernel invariant: report it and stop. */
#include "board.h"
#include "port.h"

void port_panic(const char *message)
{
    __asm volatile("cpsid i");
    board_puts("\nPANIC: stack overflow or corrupt task: ");
    board_puts(message ? message : "?");
    board_puts("\n");
    board_exit(3);
}
