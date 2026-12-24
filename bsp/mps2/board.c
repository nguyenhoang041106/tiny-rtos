#include "board.h"

#include <stdint.h>

/* CMSDK APB UART 0. */
#define UART0_BASE    0x40004000u
#define UART_DATA     (*(volatile uint32_t *)(UART0_BASE + 0x00))
#define UART_STATE    (*(volatile uint32_t *)(UART0_BASE + 0x04))
#define UART_CTRL     (*(volatile uint32_t *)(UART0_BASE + 0x08))
#define UART_INTCLEAR (*(volatile uint32_t *)(UART0_BASE + 0x0C))
#define UART_BAUDDIV  (*(volatile uint32_t *)(UART0_BASE + 0x10))

#define MPU_CTRL      (*(volatile uint32_t *)0xE000ED94u)

#define STATE_TX_FULL 1u
#define STATE_RX_FULL 2u
#define CTRL_TX_EN    1u
#define CTRL_RX_EN    2u
#define CTRL_RX_IRQ   8u
#define INT_RX        2u

#define NVIC_ISER0    (*(volatile uint32_t *)0xE000E100u)
#define NVIC_IPR      ((volatile uint8_t *)0xE000E400u)
#define UART0_RX_IRQ  0
/* Less urgent than the kernel's mask, so the handler may call the kernel. */
#define UART0_RX_PRIO 0xA0u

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
    for (; *s; s++) {
        if (*s == '\n')
            board_putc('\r');
        board_putc(*s);
    }
}

void board_uart_rx_start(void)
{
    NVIC_IPR[UART0_RX_IRQ] = UART0_RX_PRIO;
    NVIC_ISER0 = 1u << UART0_RX_IRQ;
    UART_CTRL = CTRL_TX_EN | CTRL_RX_EN | CTRL_RX_IRQ;
}

void board_uart_rx_ack(void)
{
    UART_INTCLEAR = INT_RX;
}

int board_getc(void)
{
    return (UART_STATE & STATE_RX_FULL) ? (int)(UART_DATA & 0xFFu) : -1;
}

void board_exit(int status)
{
    /* QEMU reads the block below through the protection unit, page by page,
     * and fails if a stack guard begins the page. The run is over anyway. */
    MPU_CTRL = 0;
    __asm volatile("dsb\nisb" ::: "memory");


    /* SYS_EXIT_EXTENDED: block holds the reason "application exit" and the
     * status code. */
    volatile uint32_t block[2] = { 0x20026u, (uint32_t)status };
    register uint32_t op __asm("r0") = 0x20u;
    register volatile uint32_t *arg __asm("r1") = block;
    __asm volatile("bkpt 0xab" : : "r"(op), "r"(arg) : "memory");
    for (;;) {
    }
}
