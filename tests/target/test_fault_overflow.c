/* A task that recurses without end must be stopped at the bottom of its own
 * stack, before it writes over anything else, and be named. */
#include "target_check.h"

static rtos_task_t task;
static uint32_t stack[128];
static uint32_t neighbour[64]; /* likely just below the stack in memory */
static volatile uint32_t sink;

static __attribute__((noinline)) uint32_t recurse(uint32_t depth)
{
    volatile uint32_t pad[4];
    pad[0] = depth;
    if (depth > 0)
        sink = recurse(depth - 1);
    return pad[0];
}

static void deep(void *arg)
{
    (void)arg;
    sink = recurse(100000);
    say("FAIL the overflow was not caught\n");
    board_exit(1);
}

int main(void)
{
    rtos_init();
    neighbour[0] = sink;
    say("EXPECT PANIC: stack overflow in task deep\n");
    rtos_task_create(&task, "deep", deep, NULL, 1, stack, 128);
    rtos_start();
    return 1;
}
