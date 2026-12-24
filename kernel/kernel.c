/* The scheduler: ready lists, the timeout list, the tick and task creation. */
#include "kernel.h"

#include <string.h>

#include "format.h"
#include "list.h"
#include "port.h"

#define STACK_FILL       0xA5A5A5A5u
#define IDLE_STACK_WORDS 128u

_Static_assert(offsetof(rtos_task_t, sp) == 0, "the port relies on this");
_Static_assert(RTOS_PRIORITIES <= 32, "the ready bitmap is one word");

rtos_task_t *volatile kernel_current;

static rtos_node_t ready[RTOS_PRIORITIES];
static uint32_t ready_bits; /* bit n set: ready[n] is not empty */
static rtos_node_t sleepers; /* earliest wake tick first */
static rtos_task_t *last_ran[RTOS_PRIORITIES]; /* latest holder of the CPU */
static uint32_t ran_bits; /* priorities that had the CPU since the last tick */
static rtos_task_t *all_tasks;
static uint8_t next_id;
static volatile rtos_tick_t ticks;
static bool started;

static rtos_task_t idle_task;
static uint32_t idle_stack[IDLE_STACK_WORDS];

/* ---- ready lists ---------------------------------------------------- */

static void ready_add(rtos_task_t *t, bool front)
{
    if (front)
        list_push_front(&ready[t->priority], &t->run_node);
    else
        list_push_back(&ready[t->priority], &t->run_node);
    ready_bits |= 1u << t->priority;
    t->state = RTOS_TASK_READY;
}

static void ready_remove(rtos_task_t *t)
{
    list_remove(&t->run_node);
    if (list_empty(&ready[t->priority]))
        ready_bits &= ~(1u << t->priority);
}

static rtos_task_t *ready_top(void)
{
    /* The idle task is always ready, so the bitmap is never zero. */
    unsigned top = 31u - (unsigned)__builtin_clz(ready_bits);
    return ready[top].next->owner;
}

/* ---- time slices ---------------------------------------------------- */

static void note_ran(rtos_task_t *t)
{
    last_ran[t->priority] = t;
    ran_bits |= 1u << t->priority;
}

/* One tick is one time slice. A task's slice ends at the first tick after it
 * has had the CPU, whether or not it is the one the tick interrupts: otherwise
 * a more urgent task that always runs across the tick would leave the same
 * task at the front of a lower list for ever. */
static void end_slices(void)
{
    for (; ran_bits; ran_bits &= ran_bits - 1u) {
        unsigned p = (unsigned)__builtin_ctz(ran_bits);
        rtos_node_t *node = &last_ran[p]->run_node; /* compared, not read */
        if (ready[p].next == node) {
            list_remove(node);
            list_push_back(&ready[p], node);
        }
    }
}

/* ---- wait queues ---------------------------------------------------- */

void waitq_init(rtos_waitq_t *queue)
{
    list_init(&queue->head);
}

rtos_task_t *waitq_first(const rtos_waitq_t *queue)
{
    return list_empty(&queue->head) ? NULL : queue->head.next->owner;
}

void waitq_insert(rtos_waitq_t *queue, rtos_task_t *task)
{
    rtos_node_t *at = queue->head.next;
    while (at != &queue->head && at->owner->priority >= task->priority)
        at = at->next;
    list_insert_before(at, &task->wait_node);
    task->waiting_in = queue;
}

void waitq_remove(rtos_task_t *task)
{
    list_remove(&task->wait_node);
    task->waiting_in = NULL;
}

/* ---- blocking and waking -------------------------------------------- */

static void sleepers_add(rtos_task_t *t, rtos_tick_t timeout)
{
    t->wake_tick = ticks + timeout;
    rtos_node_t *at = sleepers.next;
    /* Signed difference keeps the order right when the counter wraps. */
    while (at != &sleepers &&
           (int32_t)(at->owner->wake_tick - t->wake_tick) <= 0)
        at = at->next;
    list_insert_before(at, &t->run_node);
}

bool kernel_can_block(void)
{
    return started && !port_in_isr() && !port_interrupts_masked();
}

rtos_status_t kernel_check_timeout(rtos_tick_t timeout)
{
    return timeout > RTOS_MAX_TIMEOUT && timeout != RTOS_WAIT_FOREVER
               ? RTOS_ERR_PARAM
               : RTOS_OK;
}

void kernel_block(rtos_waitq_t *queue, rtos_tick_t timeout)
{
    rtos_task_t *t = kernel_current;
    ready_remove(t);
    t->state = queue ? RTOS_TASK_BLOCKED : RTOS_TASK_SLEEPING;
    if (queue)
        waitq_insert(queue, t);
    kernel_trace(queue ? RTOS_EV_BLOCK : RTOS_EV_SLEEP, t, 0);
    if (timeout != RTOS_WAIT_FOREVER)
        sleepers_add(t, timeout);
    port_yield();
}

void kernel_wake(rtos_task_t *task, rtos_status_t result)
{
    if (task->waiting_in)
        waitq_remove(task);
    if (node_linked(&task->run_node))
        list_remove(&task->run_node); /* cancel the timeout */
    task->wait_result = (uint8_t)result;
    ready_add(task, false);
    kernel_trace(RTOS_EV_READY, task, task->priority);
}

void kernel_reschedule(void)
{
    if (started && ready_top() != kernel_current)
        port_yield();
}

void kernel_set_effective_priority(rtos_task_t *task, unsigned priority)
{
    if (task->priority == priority)
        return;
    kernel_trace(RTOS_EV_PRIO, task, (uint8_t)priority);
    if (task->state == RTOS_TASK_READY) {
        bool lowered_while_running =
            task == kernel_current && priority < task->priority;
        ready_remove(task);
        task->priority = (uint8_t)priority;
        ready_add(task, lowered_while_running);
    } else {
        rtos_waitq_t *queue = task->waiting_in;
        task->priority = (uint8_t)priority;
        if (queue) { /* keep the queue sorted */
            waitq_remove(task);
            waitq_insert(queue, task);
        }
    }
}

/* ---- tick and switch ------------------------------------------------ */

void kernel_tick(void)
{
    uint32_t key = port_enter_critical();
    if (started) {
        rtos_task_t *running = kernel_current;
        ticks++;
        running->run_ticks++;

        while (!list_empty(&sleepers)) {
            rtos_task_t *t = sleepers.next->owner;
            if ((int32_t)(ticks - t->wake_tick) < 0)
                break;
            kernel_wake(t, RTOS_TIMEOUT);
            if (t->blocked_on)
                kernel_abandon_mutex(t);
        }

        note_ran(running);
        end_slices();
        kernel_reschedule();
    }
    port_exit_critical(key);
}

void kernel_panic(const char *message)
{
    port_panic(message);
}

void kernel_switch(void)
{
    rtos_task_t *old = kernel_current;
    if (old) {
        if (old->stack[0] != STACK_FILL || (uint32_t *)old->sp < old->stack) {
            static char message[64];
            fmt_snprintf(message, sizeof message, "stack overflow in task %s",
                         old->name);
            kernel_panic(message);
        }
        note_ran(old);
    }

    rtos_task_t *next = ready_top();
    note_ran(next);
    kernel_current = next;
    if (next != old) {
        next->switches++;
        kernel_trace(RTOS_EV_RUN, next, 0);
    }
    port_set_guard(next->stack - KERNEL_GUARD_WORDS);
}

/* ---- public API ----------------------------------------------------- */

size_t rtos_task_list(rtos_task_info_t *out, size_t max)
{
    size_t n = 0;
    uint32_t key = port_enter_critical();
    for (rtos_task_t *t = all_tasks; t && n < max; t = t->next_all, n++) {
        size_t unused = 0;
        while (unused < t->stack_words && t->stack[unused] == STACK_FILL)
            unused++;
        out[n] = (rtos_task_info_t){
            .name = t->name,
            .id = t->id,
            .state = t->state,
            .priority = t->priority,
            .base_priority = t->base_priority,
            .run_ticks = t->run_ticks,
            .switches = t->switches,
            .stack_words = t->stack_words,
            .stack_unused = unused,
        };
    }
    port_exit_critical(key);
    return n;
}

uint32_t rtos_critical_enter(void)
{
    return port_enter_critical();
}

void rtos_critical_exit(uint32_t key)
{
    port_exit_critical(key);
}

static rtos_status_t create(rtos_task_t *task, const char *name,
                            void (*entry)(void *), void *arg,
                            unsigned priority, uint32_t *stack,
                            size_t stack_words)
{
    uint32_t key = port_enter_critical();
    for (rtos_task_t *t = all_tasks; t; t = t->next_all) {
        /* A finished task is still current until the switch happens. */
        if (t == task &&
            (t->state != RTOS_TASK_DONE || t == kernel_current)) {
            port_exit_critical(key);
            return RTOS_ERR_PARAM;
        }
    }

    bool listed = false;
    for (rtos_task_t *t = all_tasks; t; t = t->next_all)
        listed = listed || t == task;
    rtos_task_t *next_all = listed ? task->next_all : NULL;
    uint8_t id = listed ? task->id : 0;

    memset(task, 0, sizeof *task);
    for (size_t i = 0; i < stack_words; i++)
        stack[i] = STACK_FILL;

    /* The lowest aligned 32-byte block is the guard, which the port makes
     * inaccessible while the task runs. The task gets what lies above it. */
    uint32_t *guard = (uint32_t *)(((uintptr_t)stack + 31u) & ~(uintptr_t)31u);
    uint32_t *usable = guard + KERNEL_GUARD_WORDS;
    stack_words -= (size_t)(usable - stack);

    task->name = name;
    task->stack = usable;
    task->stack_words = stack_words;
    task->base_priority = task->priority = (uint8_t)priority;
    node_init(&task->run_node, task);
    node_init(&task->wait_node, task);
    task->sp = port_init_stack(usable + stack_words, entry, arg, rtos_task_exit);

    if (listed) {
        task->next_all = next_all;
    } else {
        /* Append, so listings show tasks in creation order. */
        rtos_task_t **link = &all_tasks;
        while (*link)
            link = &(*link)->next_all;
        *link = task;
    }

    ready_add(task, false);
    task->id = listed ? id : next_id++;
    kernel_trace(RTOS_EV_READY, task, task->priority);
    kernel_reschedule();
    port_exit_critical(key);
    return RTOS_OK;
}

rtos_status_t rtos_task_create(rtos_task_t *task, const char *name,
                               void (*entry)(void *), void *arg,
                               unsigned priority, uint32_t *stack,
                               size_t stack_words)
{
    if (!task || !entry || !stack || priority == 0 ||
        priority >= RTOS_PRIORITIES || stack_words < RTOS_MIN_STACK_WORDS)
        return RTOS_ERR_PARAM;
    return create(task, name, entry, arg, priority, stack, stack_words);
}

static void idle_entry(void *arg)
{
    (void)arg;
    for (;;) {
#ifdef __arm__
        __asm volatile("wfi");
#endif
    }
}

void rtos_init(void)
{
    for (unsigned i = 0; i < RTOS_PRIORITIES; i++)
        list_init(&ready[i]);
    list_init(&sleepers);
    ready_bits = 0;
    ran_bits = 0;
    all_tasks = NULL;
    next_id = 0;
    kernel_trace_reset();
    kernel_current = NULL;
    ticks = 0;
    started = false;
}

void rtos_start(void)
{
    create(&idle_task, "idle", idle_entry, NULL, 0, idle_stack,
           IDLE_STACK_WORDS);
    uint32_t key = port_enter_critical();
    started = true;
    kernel_current = ready_top();
    kernel_current->switches = 1;
    port_set_guard(kernel_current->stack - KERNEL_GUARD_WORDS);
    port_start(); /* unmasks as the first task begins */
    port_exit_critical(key); /* only reached by the PC test port */
}

rtos_tick_t rtos_now(void)
{
    return ticks;
}

void kernel_set_ticks(rtos_tick_t value)
{
    ticks = value;
}

rtos_task_t *kernel_first_task(void)
{
    return all_tasks;
}

rtos_task_t *rtos_self(void)
{
    return kernel_current;
}

rtos_status_t rtos_task_release(rtos_task_t *task)
{
    rtos_status_t status = RTOS_ERR_PARAM;
    uint32_t key = port_enter_critical();
    for (rtos_task_t **link = &all_tasks; *link; link = &(*link)->next_all) {
        if (*link != task)
            continue;
        if (task->state == RTOS_TASK_DONE && task != kernel_current) {
            *link = task->next_all;
            status = RTOS_OK;
        }
        break;
    }
    port_exit_critical(key);
    return status;
}

void rtos_task_exit(void)
{
    /* In either case the switch could never happen and the system would hang
     * without a word. */
    if (port_in_isr() || !kernel_current) {
        kernel_panic("rtos_task_exit called outside a task");
        return;
    }
    if (port_interrupts_masked()) {
        kernel_panic("task exited inside a critical section");
        return;
    }
    uint32_t key = port_enter_critical();
    rtos_task_t *t = kernel_current;
    if (t->held) /* its waiters would be stuck for ever */
        kernel_panic("task exited holding a mutex");
    ready_remove(t);
    t->state = RTOS_TASK_DONE;
    kernel_trace(RTOS_EV_EXIT, t, 0);
    port_yield();
    port_exit_critical(key);
    /* On hardware the switch happens above and this is never reached. */
#ifdef __arm__
    for (;;) {
    }
#endif
}

rtos_status_t rtos_task_set_priority(rtos_task_t *task, unsigned priority)
{
    if (!task || priority == 0 || priority >= RTOS_PRIORITIES)
        return RTOS_ERR_PARAM;
    uint32_t key = port_enter_critical();
    task->base_priority = (uint8_t)priority;
    kernel_update_priority(task);
    kernel_reschedule();
    port_exit_critical(key);
    return RTOS_OK;
}

void rtos_yield(void)
{
    uint32_t key = port_enter_critical();
    if (started && !port_in_isr()) {
        rtos_task_t *t = kernel_current;
        list_remove(&t->run_node);
        list_push_back(&ready[t->priority], &t->run_node);
        kernel_reschedule();
    }
    port_exit_critical(key);
}

rtos_status_t rtos_delay(rtos_tick_t timeout)
{
    if (timeout > RTOS_MAX_TIMEOUT)
        return RTOS_ERR_PARAM;
    if (!kernel_can_block())
        return RTOS_ERR_CONTEXT;
    if (timeout == 0) {
        rtos_yield();
        return RTOS_OK;
    }
    uint32_t key = port_enter_critical();
    kernel_block(NULL, timeout);
    port_exit_critical(key);
    return RTOS_OK;
}

rtos_status_t rtos_delay_until(rtos_tick_t *last, rtos_tick_t period)
{
    if (!last || period == 0 || period > RTOS_MAX_TIMEOUT)
        return RTOS_ERR_PARAM;
    if (!kernel_can_block())
        return RTOS_ERR_CONTEXT;
    uint32_t key = port_enter_critical();
    rtos_tick_t next = *last + period;
    int32_t wait = (int32_t)(next - ticks);
    *last = next;
    if (wait > 0)
        kernel_block(NULL, (rtos_tick_t)wait);
    port_exit_critical(key);
    return wait < 0 ? RTOS_TIMEOUT : RTOS_OK;
}
