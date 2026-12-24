/* An interrupt at a priority that critical sections do not mask could break
 * the kernel's lists. Its first kernel call must be refused loudly. */
#include "target_check.h"

#define NVIC_ISER0    (*(volatile uint32_t *)0xE000E100u)
#define NVIC_ISPR0    (*(volatile uint32_t *)0xE000E200u)
#define TEST_IRQ      6

static rtos_task_t task;
static uint32_t stack[128];
static rtos_sem_t sem;

void IRQ6_Handler(void);
void IRQ6_Handler(void)
{
    rtos_sem_post(&sem);
}

static void pender(void *arg)
{
    (void)arg;
    NVIC_ISER0 = 1u << TEST_IRQ; /* priority left at its reset value, 0 */
    NVIC_ISPR0 = 1u << TEST_IRQ;
    __asm volatile("dsb\nisb");
    say("FAIL the call was accepted\n");
    board_exit(1);
}

int main(void)
{
    rtos_init();
    rtos_sem_init(&sem, 0, 1);
    say("EXPECT PANIC: interrupt too urgent to call the kernel\n");
    rtos_task_create(&task, "pender", pender, NULL, 1, stack, 128);
    rtos_start();
    return 1;
}
