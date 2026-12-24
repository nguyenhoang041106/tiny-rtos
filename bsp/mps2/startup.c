/* Vector table and reset handler. */
#include <stdint.h>

#include "board.h"

extern uint32_t __data_load, __data_start, __data_end;
extern uint32_t __bss_start, __bss_end, __stack_top;

int main(void);
void Reset_Handler(void);
void Default_Handler(void);

/* The kernel port and drivers override the ones they use. */
#define WEAK_HANDLER __attribute__((weak, alias("Default_Handler")))
void NMI_Handler(void) WEAK_HANDLER;
void HardFault_Handler(void) WEAK_HANDLER;
void MemManage_Handler(void) WEAK_HANDLER;
void BusFault_Handler(void) WEAK_HANDLER;
void UsageFault_Handler(void) WEAK_HANDLER;
void SVC_Handler(void) WEAK_HANDLER;
void DebugMon_Handler(void) WEAK_HANDLER;
void PendSV_Handler(void) WEAK_HANDLER;
void SysTick_Handler(void) WEAK_HANDLER;
void UART0_RX_Handler(void) WEAK_HANDLER;
void IRQ6_Handler(void) WEAK_HANDLER;
void TIMER0_Handler(void) WEAK_HANDLER;

typedef void (*vector_t)(void);

__attribute__((section(".vectors"), used))
static const vector_t vectors[16 + 32] = {
    (vector_t)&__stack_top,
    Reset_Handler,
    NMI_Handler,
    HardFault_Handler,
    MemManage_Handler,
    BusFault_Handler,
    UsageFault_Handler,
    0, 0, 0, 0,
    SVC_Handler,
    DebugMon_Handler,
    0,
    PendSV_Handler,
    SysTick_Handler,
    /* External interrupts, AN385 numbering. */
    [16 + 0] = UART0_RX_Handler,
    [16 + 1] = Default_Handler,
    [16 + 2] = Default_Handler,
    [16 + 3] = Default_Handler,
    [16 + 4] = Default_Handler,
    [16 + 5] = Default_Handler,
    [16 + 6] = IRQ6_Handler, /* unused by the board; tests raise it */
    [16 + 7] = Default_Handler,
    [16 + 8] = TIMER0_Handler,
};

void Reset_Handler(void)
{
    uint32_t *src = &__data_load;
    for (uint32_t *dst = &__data_start; dst < &__data_end;)
        *dst++ = *src++;
    for (uint32_t *dst = &__bss_start; dst < &__bss_end;)
        *dst++ = 0;

    board_init();
    board_exit(main());
}

void Default_Handler(void)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    board_puts("\nunexpected exception ");
    board_putc((char)('0' + (ipsr / 10) % 10));
    board_putc((char)('0' + ipsr % 10));
    board_puts("\n");
    board_exit(2);
}
