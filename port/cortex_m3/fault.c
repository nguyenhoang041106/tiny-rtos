/* Turns a CPU fault into a readable panic: what happened, in which task and
 * at what address. */
#include <stdint.h>

#include "board.h"
#include "format.h"
#include "kernel.h"

#define REG32(addr)     (*(volatile uint32_t *)(addr))
#define SCB_CFSR        REG32(0xE000ED28u)
#define SCB_MMFAR       REG32(0xE000ED34u)
#define SCB_BFAR        REG32(0xE000ED38u)
#define MPU_CTRL        REG32(0xE000ED94u)

#define CFSR_MSTKERR    (1u << 4) /* no room to save registers */
#define CFSR_MMARVALID  (1u << 7)
#define CFSR_BFARVALID  (1u << 15)
#define CFSR_DIVBYZERO  (1u << 25)

#define EXC_RETURN_PSP  (1u << 2) /* the fault interrupted a task */

__attribute__((used, noreturn))
static void fault_report(const uint32_t *frame, uint32_t exc_return)
{
    /* The frame may lie inside a stack guard. */
    MPU_CTRL = 0;
    __asm volatile("dsb\nisb" ::: "memory");

    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    static const char *const kinds[] = {"HardFault", "MemManage fault",
                                        "BusFault", "UsageFault"};
    const char *kind = ipsr >= 3 && ipsr <= 6 ? kinds[ipsr - 3] : "fault";

    uint32_t cfsr = SCB_CFSR;
    int has_address = (cfsr & (CFSR_MMARVALID | CFSR_BFARVALID)) != 0;
    uint32_t address = (cfsr & CFSR_MMARVALID) ? SCB_MMFAR : SCB_BFAR;

    const rtos_task_t *task = kernel_current;
    int overflow = 0;
    if (task) {
        uint32_t guard = (uint32_t)(task->stack - KERNEL_GUARD_WORDS);
        overflow = (cfsr & CFSR_MSTKERR) != 0 ||
                   ((cfsr & CFSR_MMARVALID) &&
                    address - guard < KERNEL_GUARD_WORDS * 4u);
    }

    char line[96];
    if (overflow)
        fmt_snprintf(line, sizeof line, "\nPANIC: stack overflow in task %s\n",
                     task->name);
    else if (task && (exc_return & EXC_RETURN_PSP))
        fmt_snprintf(line, sizeof line, "\nPANIC: %s in task %s\n", kind,
                     task->name);
    else
        fmt_snprintf(line, sizeof line, "\nPANIC: %s outside any task\n",
                     kind);
    board_puts(line);

    if (cfsr & CFSR_DIVBYZERO)
        board_puts("  divide by zero\n");
    fmt_snprintf(line, sizeof line, "  CFSR 0x%08lx", (unsigned long)cfsr);
    board_puts(line);
    if (has_address) {
        fmt_snprintf(line, sizeof line, ", address 0x%08lx",
                     (unsigned long)address);
        board_puts(line);
    }
    board_puts("\n");

    /* The registers the CPU saved: r0-r3, r12, lr, pc, xPSR. */
    uint32_t at = (uint32_t)frame;
    if (!(cfsr & CFSR_MSTKERR) && !(at & 3u) &&
        at - BOARD_RAM_BASE <= BOARD_RAM_SIZE - 32u) {
        fmt_snprintf(line, sizeof line, "  pc 0x%08lx  lr 0x%08lx  sp 0x%08lx\n",
                     (unsigned long)frame[6], (unsigned long)frame[5],
                     (unsigned long)at);
        board_puts(line);
    }
    board_exit(3);
}

__attribute__((naked)) static void fault_entry(void)
{
    __asm volatile(
        "cpsid i\n"
        "tst lr, #4\n"
        "ite eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "mov r1, lr\n"
        "b fault_report\n");
}

void HardFault_Handler(void) __attribute__((alias("fault_entry")));
void MemManage_Handler(void) __attribute__((alias("fault_entry")));
void BusFault_Handler(void) __attribute__((alias("fault_entry")));
void UsageFault_Handler(void) __attribute__((alias("fault_entry")));
