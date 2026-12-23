/* Division by zero must not silently give zero, which is the Cortex-M
 * default. */
#include "target_check.h"

static rtos_task_t task;
static uint32_t stack[128];
static volatile int zero, result;

static void divider(void *arg)
{
    (void)arg;
    result = 100 / zero;
    say("FAIL the division was not caught\n");
    board_exit(1);
}

int main(void)
{
    rtos_init();
    say("EXPECT PANIC: UsageFault in task divider\n");
    say("EXPECT divide by zero\n");
    rtos_task_create(&task, "divider", divider, NULL, 1, stack, 128);
    rtos_start();
    return 1;
}
