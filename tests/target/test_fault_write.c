/* Writing through a null pointer must fault (code memory is read-only) and be
 * reported with the task and the address. */
#include "target_check.h"

static rtos_task_t task;
static uint32_t stack[128];
static uint32_t *volatile nowhere;

static void writer(void *arg)
{
    (void)arg;
    *nowhere = 1;
    say("FAIL the write was not caught\n");
    board_exit(1);
}

int main(void)
{
    rtos_init();
    say("EXPECT PANIC: MemManage fault in task writer\n");
    say("EXPECT address 0x00000000\n");
    rtos_task_create(&task, "writer", writer, NULL, 1, stack, 128);
    rtos_start();
    return 1;
}
