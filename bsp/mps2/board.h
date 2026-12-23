/* The little the programs need from the board: serial port and exit. */
#ifndef BOARD_H
#define BOARD_H

/* Code memory, which the port makes read-only. */
#define BOARD_CODE_BASE      0x00000000u
#define BOARD_CODE_SIZE_LOG2 22u /* 4 MB */
#define BOARD_RAM_BASE       0x20000000u
#define BOARD_RAM_SIZE       0x00400000u

#define BOARD_CPU_HZ 25000000u

void board_init(void);
void board_putc(char c);
void board_puts(const char *s); /* sends CR before each LF */
/* Turns on the receive interrupt (UART0_RX_Handler). */
void board_uart_rx_start(void);
void board_uart_rx_ack(void);
int board_getc(void); /* -1 if nothing has arrived */
/* Ends QEMU with this status, through semihosting. */
void board_exit(int status) __attribute__((noreturn));

#endif
