/* Runs a task script loaded into memory by QEMU and prints what happened, for
 * tools/diff_test.py to compare with the Python model. The log is printed only
 * at the end, so that printing does not disturb the timing. */
#include "kernel.h"
#include "target_check.h"

#define SCENARIO      ((const volatile int32_t *)0x20300000u)
#define MAGIC         0x53434E31
#define MAX_TASKS     8
#define MUTEXES       3
#define SEMS          2
#define MAX_CAPACITY  4
#define MAX_LOG       1500
#define STACK_WORDS   200

enum { OP_BURN, OP_SLEEP, OP_YIELD, OP_LOCK, OP_UNLOCK, OP_WAIT, OP_POST,
       OP_SEND, OP_RECV, OP_SETPRIO };

struct op {
    int32_t kind, a, b;
};

struct entry {
    uint16_t tick;
    uint8_t task, pc, status;
    int16_t value;
    uint8_t prio[MAX_TASKS];
};

static rtos_task_t tasks[MAX_TASKS], controller;
static uint32_t stacks[MAX_TASKS][STACK_WORDS], controller_stack[256];
static const struct op *ops[MAX_TASKS];
static int op_count[MAX_TASKS], task_count;
static rtos_mutex_t mutexes[MUTEXES];
static rtos_sem_t sems[SEMS];
static rtos_queue_t queue;
static int32_t storage[MAX_CAPACITY];
static struct entry log_entries[MAX_LOG];
static int logged, horizon;
static rtos_tick_t origin;

static rtos_tick_t timeout_of(int32_t t)
{
    return t < 0 ? RTOS_WAIT_FOREVER : (rtos_tick_t)t;
}

static void record(int task, int pc, int status, int value)
{
    uint32_t key = rtos_critical_enter();
    if (logged < MAX_LOG) {
        struct entry *e = &log_entries[logged++];
        e->tick = (uint16_t)(rtos_now() - origin);
        e->task = (uint8_t)task;
        e->pc = (uint8_t)pc;
        e->status = (uint8_t)status;
        e->value = (int16_t)value;
        for (int i = 0; i < task_count; i++)
            e->prio[i] = tasks[i].priority;
    }
    rtos_critical_exit(key);
}

static void script(void *arg)
{
    int me = (int)(uintptr_t)arg;
    for (int pc = 0; pc < op_count[me]; pc++) {
        struct op op = ops[me][pc];
        int status = RTOS_OK;
        int32_t value = 0;
        switch (op.kind) {
        case OP_BURN: {
            const volatile uint32_t *ran = &tasks[me].run_ticks;
            uint32_t from = *ran;
            while (*ran - from < (uint32_t)op.a) {
            }
            break;
        }
        case OP_SLEEP: status = rtos_delay((rtos_tick_t)op.a); break;
        case OP_YIELD: rtos_yield(); break;
        case OP_LOCK:
            status = rtos_mutex_lock(&mutexes[op.a], timeout_of(op.b));
            break;
        case OP_UNLOCK: status = rtos_mutex_unlock(&mutexes[op.a]); break;
        case OP_WAIT:
            status = rtos_sem_wait(&sems[op.a], timeout_of(op.b));
            break;
        case OP_POST: status = rtos_sem_post(&sems[op.a]); break;
        case OP_SEND:
            status = rtos_queue_send(&queue, &op.a, timeout_of(op.b));
            break;
        case OP_RECV:
            status = rtos_queue_receive(&queue, &value, timeout_of(op.b));
            if (status != RTOS_OK)
                value = 0;
            break;
        case OP_SETPRIO:
            if (tasks[op.a].state != RTOS_TASK_DONE)
                rtos_task_set_priority(&tasks[op.a], (unsigned)op.b);
            break;
        }
        record(me, pc, status, value);
    }
}

static void control(void *arg)
{
    (void)arg;
    const volatile int32_t *p = SCENARIO + 1;
    task_count = *p++;
    horizon = *p++;
    for (int i = 0; i < MUTEXES; i++)
        rtos_mutex_init(&mutexes[i], *p++ ? RTOS_MUTEX_INHERIT
                                          : RTOS_MUTEX_NO_INHERIT);
    for (int i = 0; i < SEMS; i++) {
        uint32_t initial = (uint32_t)*p++;
        uint32_t max = (uint32_t)*p++;
        rtos_sem_init(&sems[i], initial, max);
    }
    rtos_queue_init(&queue, storage, sizeof storage[0], (size_t)*p++);

    rtos_delay(1); /* start just after a tick */
    origin = rtos_now();
    for (int i = 0; i < task_count; i++) {
        unsigned priority = (unsigned)*p++;
        op_count[i] = *p++;
        ops[i] = (const struct op *)(uintptr_t)p;
        p += 3 * op_count[i];
        rtos_task_create(&tasks[i], "s", script, (void *)(uintptr_t)i,
                         priority, stacks[i], STACK_WORDS);
    }
    rtos_delay((rtos_tick_t)horizon);

    /* The script tasks cannot run now, but ticks go on and can end their
     * waits, so copy the final state before the slow business of printing. */
    uint8_t final_state[MAX_TASKS], final_prio[MAX_TASKS];
    int final_owner[MUTEXES];
    uint32_t key = rtos_critical_enter();
    for (int t = 0; t < task_count; t++) {
        final_state[t] = tasks[t].state;
        final_prio[t] = tasks[t].priority;
    }
    for (int m = 0; m < MUTEXES; m++) {
        final_owner[m] = -1;
        for (int t = 0; t < task_count; t++)
            if (mutexes[m].owner == &tasks[t])
                final_owner[m] = t;
    }
    rtos_critical_exit(key);

    for (int i = 0; i < logged; i++) {
        const struct entry *e = &log_entries[i];
        say("L %u %u %u %u %d", e->tick, e->task, e->pc, e->status, e->value);
        for (int t = 0; t < task_count; t++)
            say(" %u", e->prio[t]);
        say("\n");
    }
    static const char *const state[] = { "?", "ready", "sleep", "block",
                                         "done" };
    say("END");
    for (int t = 0; t < task_count; t++)
        say(" %s:%u", state[final_state[t]], final_prio[t]);
    say("\nOWN");
    for (int m = 0; m < MUTEXES; m++)
        say(" %d", final_owner[m]);
    say("\n");
    finish("diff");
}

int main(void)
{
    if (SCENARIO[0] != MAGIC) {
        board_puts("FAIL no scenario loaded\n");
        return 1;
    }
    rtos_init();
    rtos_task_create(&controller, "ctl", control, NULL, 30, controller_stack,
                     256);
    rtos_start();
    return 1;
}
