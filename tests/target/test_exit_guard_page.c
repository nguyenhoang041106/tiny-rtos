/* A task may end the run whatever the address of its stack. QEMU reads the
 * exit request from that stack through the protection unit, one 1 KB page at a
 * time, so a guard at the start of the page once made the run hang. */
#include "target_check.h"

static rtos_task_t task;
static uint32_t stack[128] __attribute__((aligned(1024)));

static void ender(void *arg)
{
    (void)arg;
    finish("exit_guard_page");
}

int main(void)
{
    rtos_init();
    rtos_task_create(&task, "ender", ender, NULL, 1, stack, 128);
    rtos_start();
    return 1;
}
