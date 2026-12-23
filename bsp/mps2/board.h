/* The little the programs need from the board: serial port and exit. */
#ifndef BOARD_H
#define BOARD_H

#define BOARD_CPU_HZ 25000000u

void board_init(void);
void board_putc(char c);
void board_puts(const char *s);
/* Ends QEMU with this status, through semihosting. */
void board_exit(int status) __attribute__((noreturn));

#endif
