/* Cortex-M3 port: critical sections, the SysTick tick and the context switch.
 *
 * Tasks run in thread mode on the process stack (PSP). Handlers use the main
 * stack (MSP). On exception entry the CPU itself pushes r0-r3, r12, lr, pc
 * and xPSR onto the running task's stack; the switch saves the rest. */
#include "port.h"

#include "board.h"
#include "kernel.h"

#define REG32(addr)     (*(volatile uint32_t *)(addr))
#define SCB_ICSR        REG32(0xE000ED04u)
#define SCB_SHPR3       REG32(0xE000ED20u)
#define SYST_CSR        REG32(0xE000E010u)
#define SYST_RVR        REG32(0xE000E014u)
#define SYST_CVR        REG32(0xE000E018u)

#define ICSR_PENDSVSET  (1u << 28)

/* Interrupts at this priority value or a larger (less urgent) one are masked
 * in critical sections, and only they may call the kernel. */
#define KERNEL_BASEPRI_ASM 0x80
#define KERNEL_BASEPRI     ((uint32_t)KERNEL_BASEPRI_ASM)

#define STR_(x) #x
#define STR(x)  STR_(x)

#define EXC_RETURN_THREAD_PSP 0xFFFFFFFDu

uint32_t port_enter_critical(void)
{
    uint32_t previous;
    __asm volatile("mrs %0, basepri\n"
                   "msr basepri, %1\n"
                   "dsb\n"
                   "isb"
                   : "=&r"(previous)
                   : "r"(KERNEL_BASEPRI)
                   : "memory");
    return previous;
}

void port_exit_critical(uint32_t previous)
{
    /* The isb lets a pending switch happen before the next instruction. */
    __asm volatile("msr basepri, %0\n"
                   "isb"
                   :
                   : "r"(previous)
                   : "memory");
}

void port_yield(void)
{
    SCB_ICSR = ICSR_PENDSVSET;
    __asm volatile("dsb\nisb" ::: "memory");
}

bool port_in_isr(void)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    return ipsr != 0;
}

bool port_interrupts_masked(void)
{
    uint32_t basepri, primask;
    __asm volatile("mrs %0, basepri" : "=r"(basepri));
    __asm volatile("mrs %0, primask" : "=r"(primask));
    return basepri != 0 || primask != 0;
}

void *port_init_stack(uint32_t *top, void (*entry)(void *), void *arg,
                      void (*on_return)(void))
{
    /* The ABI wants an 8-byte aligned stack at function entry. */
    uint32_t *sp = (uint32_t *)((uintptr_t)top & ~(uintptr_t)7);

    /* The frame the CPU pops on exception return. */
    *--sp = 0x01000000u;                      /* xPSR: Thumb state */
    *--sp = (uint32_t)(uintptr_t)entry & ~1u; /* pc */
    *--sp = (uint32_t)(uintptr_t)on_return;   /* lr */
    *--sp = 0;                                /* r12 */
    *--sp = 0;                                /* r3 */
    *--sp = 0;                                /* r2 */
    *--sp = 0;                                /* r1 */
    *--sp = (uint32_t)(uintptr_t)arg;         /* r0 */

    /* The part the context switch pops itself. */
    *--sp = EXC_RETURN_THREAD_PSP;
    for (int r = 11; r >= 4; r--)
        *--sp = 0;
    return sp;
}

void port_start(void)
{
    /* PendSV and SysTick at the least urgent level, so a switch never
     * interrupts another handler. */
    SCB_SHPR3 |= 0xFFFF0000u;
    SYST_RVR = BOARD_CPU_HZ / RTOS_TICK_HZ - 1u;
    SYST_CVR = 0;
    SYST_CSR = 7; /* processor clock, interrupt, enable */

    /* The caller left interrupts masked; SVC_Handler unmasks them once the
     * first task's stack is in place. SVC itself is not masked by BASEPRI. */
    __asm volatile("ldr r0, =0xE000ED08\n" /* VTOR */
                   "ldr r0, [r0]\n"
                   "ldr r0, [r0]\n"        /* initial main stack pointer */
                   "msr msp, r0\n"         /* handlers get the whole stack */
                   "cpsie i\n"
                   "dsb\n"
                   "isb\n"
                   "svc 0\n");
    __builtin_unreachable();
}

__attribute__((naked)) void SVC_Handler(void)
{
    __asm volatile(
        "ldr r0, =kernel_current\n"
        "ldr r0, [r0]\n"
        "ldr r0, [r0]\n" /* task->sp */
        "ldmia r0!, {r4-r11, lr}\n"
        "msr psp, r0\n"
        "mov r0, #0\n"
        "msr basepri, r0\n"
        "isb\n"
        "bx lr\n");
}

__attribute__((naked)) void PendSV_Handler(void)
{
    __asm volatile(
        "mrs r0, psp\n"
        "ldr r3, =kernel_current\n"
        "ldr r2, [r3]\n"
        "stmdb r0!, {r4-r11, lr}\n"
        "str r0, [r2]\n" /* old->sp */
        "mov r0, #" STR(KERNEL_BASEPRI_ASM) "\n"
        "msr basepri, r0\n"
        "dsb\n"
        "isb\n"
        "push {r3, lr}\n" /* two words: keeps MSP 8-byte aligned */
        "bl kernel_switch\n"
        "pop {r3, lr}\n"
        /* PendSV only runs when BASEPRI is zero, so zero restores it. */
        "mov r0, #0\n"
        "msr basepri, r0\n"
        "ldr r2, [r3]\n"
        "ldr r0, [r2]\n" /* new->sp */
        "ldmia r0!, {r4-r11, lr}\n"
        "msr psp, r0\n"
        "isb\n"
        "bx lr\n");
}

void SysTick_Handler(void)
{
    kernel_tick();
}
