/* The little the programs need from the board: serial port and exit. */
#ifndef BOARD_H
#define BOARD_H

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
