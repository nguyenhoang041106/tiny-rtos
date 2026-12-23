/* Mutex with priority inheritance.
 *
 * A task's effective priority is the highest of its own priority and that of
 * the first waiter on each inheriting mutex it owns. Every change that can
 * alter that (a new waiter, a release, a waiter giving up, a priority change)
 * recomputes it and passes the result along the chain: the owner may itself be
 * waiting for a mutex with another owner. */
#include "kernel.h"
#include "port.h"

static unsigned due_priority(const rtos_task_t *task)
{
    unsigned priority = task->base_priority;
    for (const rtos_mutex_t *m = task->held; m; m = m->next_held) {
        const rtos_task_t *waiter = waitq_first(&m->waiters);
        if (m->inherits && waiter && waiter->priority > priority)
            priority = waiter->priority;
    }
    return priority;
}

void kernel_update_priority(rtos_task_t *task)
{
    while (task) {
        unsigned priority = due_priority(task);
        if (priority == task->priority)
            break;
        kernel_set_effective_priority(task, priority);
        task = task->blocked_on ? task->blocked_on->owner : NULL;
    }
}

void kernel_abandon_mutex(rtos_task_t *task)
{
    rtos_mutex_t *mutex = task->blocked_on;
    task->blocked_on = NULL;
    kernel_update_priority(mutex->owner);
}

static void give_to(rtos_mutex_t *mutex, rtos_task_t *task)
{
    mutex->owner = task;
    mutex->next_held = task->held;
    task->held = mutex;
}

static bool would_deadlock(const rtos_mutex_t *mutex, const rtos_task_t *me)
{
    /* Follow owner -> the mutex it waits for -> that owner. The chain ends,
     * because no cycle is ever allowed to form. */
    const rtos_task_t *t = mutex->owner;
    while (t && t != me)
        t = t->blocked_on ? t->blocked_on->owner : NULL;
    return t == me;
}

rtos_status_t rtos_mutex_init(rtos_mutex_t *mutex,
                              rtos_mutex_protocol_t protocol)
{
    if (!mutex)
        return RTOS_ERR_PARAM;
    mutex->owner = NULL;
    mutex->next_held = NULL;
    mutex->inherits = protocol == RTOS_MUTEX_INHERIT;
    waitq_init(&mutex->waiters);
    return RTOS_OK;
}

rtos_status_t rtos_mutex_lock(rtos_mutex_t *mutex, rtos_tick_t timeout)
{
    if (!mutex || kernel_check_timeout(timeout) != RTOS_OK)
        return RTOS_ERR_PARAM;
    if (port_in_isr() || !kernel_current)
        return RTOS_ERR_CONTEXT;

    bool may_block = kernel_can_block();
    uint32_t key = port_enter_critical();
    rtos_task_t *me = kernel_current;
    rtos_status_t status;

    if (!mutex->owner) {
        give_to(mutex, me);
        status = RTOS_OK;
    } else if (mutex->owner == me) {
        status = RTOS_ERR_DEADLOCK;
    } else if (timeout == RTOS_NO_WAIT) {
        status = RTOS_TIMEOUT;
    } else if (!may_block) {
        status = RTOS_ERR_CONTEXT;
    } else if (would_deadlock(mutex, me)) {
        status = RTOS_ERR_DEADLOCK;
    } else {
        me->blocked_on = mutex;
        kernel_block(&mutex->waiters, timeout);
        kernel_update_priority(mutex->owner);
        kernel_reschedule();
        port_exit_critical(key); /* other tasks run here */
        return (rtos_status_t)me->wait_result;
    }
    port_exit_critical(key);
    return status;
}

rtos_status_t rtos_mutex_unlock(rtos_mutex_t *mutex)
{
    if (!mutex)
        return RTOS_ERR_PARAM;
    if (port_in_isr() || !kernel_current)
        return RTOS_ERR_CONTEXT;

    uint32_t key = port_enter_critical();
    rtos_task_t *me = kernel_current;
    if (mutex->owner != me) {
        port_exit_critical(key);
        return RTOS_ERR_OWNER;
    }

    rtos_mutex_t **link = &me->held;
    while (*link != mutex)
        link = &(*link)->next_held;
    *link = mutex->next_held;
    mutex->owner = NULL;

    rtos_task_t *waiter = waitq_first(&mutex->waiters);
    if (waiter) {
        waiter->blocked_on = NULL;
        kernel_wake(waiter, RTOS_OK);
        give_to(mutex, waiter);
        kernel_update_priority(waiter);
    }
    kernel_update_priority(me);
    kernel_reschedule();
    port_exit_critical(key);
    return RTOS_OK;
}
