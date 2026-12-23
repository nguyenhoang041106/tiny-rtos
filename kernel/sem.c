/* Counting semaphore. A post with a task waiting is handed to that task
 * directly, so the count stays at zero and nobody can slip in ahead of it. */
#include "kernel.h"
#include "port.h"

rtos_status_t rtos_sem_init(rtos_sem_t *sem, uint32_t initial, uint32_t max)
{
    if (!sem || max == 0 || initial > max)
        return RTOS_ERR_PARAM;
    sem->count = initial;
    sem->max = max;
    waitq_init(&sem->waiters);
    return RTOS_OK;
}

rtos_status_t rtos_sem_wait(rtos_sem_t *sem, rtos_tick_t timeout)
{
    if (!sem || kernel_check_timeout(timeout) != RTOS_OK)
        return RTOS_ERR_PARAM;

    bool may_block = kernel_can_block(); /* before masking interrupts */
    uint32_t key = port_enter_critical();
    if (sem->count > 0) {
        sem->count--;
        port_exit_critical(key);
        return RTOS_OK;
    }
    if (timeout == RTOS_NO_WAIT || !may_block) {
        port_exit_critical(key);
        return timeout == RTOS_NO_WAIT ? RTOS_TIMEOUT : RTOS_ERR_CONTEXT;
    }
    rtos_task_t *me = kernel_current;
    kernel_block(&sem->waiters, timeout);
    port_exit_critical(key); /* other tasks run here */
    return (rtos_status_t)me->wait_result;
}

rtos_status_t rtos_sem_post(rtos_sem_t *sem)
{
    if (!sem)
        return RTOS_ERR_PARAM;

    rtos_status_t status = RTOS_OK;
    uint32_t key = port_enter_critical();
    rtos_task_t *waiter = waitq_first(&sem->waiters);
    if (waiter) {
        kernel_wake(waiter, RTOS_OK);
        kernel_reschedule();
    } else if (sem->count < sem->max) {
        sem->count++;
    } else {
        status = RTOS_ERR_FULL;
    }
    port_exit_critical(key);
    return status;
}
