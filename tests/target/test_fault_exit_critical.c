/* A task that returns while holding a critical section can never be switched
 * out. That must be reported, not left as a silent hang. */
#include "target_check.h"

static rtos_task_t task;
static uint32_t stack[128];

static void leaver(void *arg)
{
    (void)arg;
    (void)rtos_critical_enter(); /* and never leaves it */
}

int main(void)
{
    rtos_init();
    say("EXPECT PANIC: task exited inside a critical section\n");
    rtos_task_create(&task, "leaver", leaver, NULL, 1, stack, 128);
    rtos_start();
    return 1;
}
