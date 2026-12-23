#include "board.h"

#include <stdint.h>

/* CMSDK APB UART 0. */
#define UART0_BASE    0x40004000u
#define UART_DATA     (*(volatile uint32_t *)(UART0_BASE + 0x00))
#define UART_STATE    (*(volatile uint32_t *)(UART0_BASE + 0x04))
#define UART_CTRL     (*(volatile uint32_t *)(UART0_BASE + 0x08))
#define UART_BAUDDIV  (*(volatile uint32_t *)(UART0_BASE + 0x10))

#define STATE_TX_FULL 1u
#define CTRL_TX_EN    1u

void board_init(void)
{
    UART_BAUDDIV = BOARD_CPU_HZ / 115200u;
    UART_CTRL = CTRL_TX_EN;
}

void board_putc(char c)
{
    while (UART_STATE & STATE_TX_FULL) {
    }
    UART_DATA = (uint8_t)c;
}

void board_puts(const char *s)
{
    while (*s)
        board_putc(*s++);
}

void board_exit(int status)
{
    /* SYS_EXIT_EXTENDED: block holds the reason "application exit" and the
     * status code. */
    volatile uint32_t block[2] = { 0x20026u, (uint32_t)status };
    register uint32_t op __asm("r0") = 0x20u;
    register volatile uint32_t *arg __asm("r1") = block;
    __asm volatile("bkpt 0xab" : : "r"(op), "r"(arg) : "memory");
    for (;;) {
    }
}
