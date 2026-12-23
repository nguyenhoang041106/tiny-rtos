/* Fixed-size message queue: a ring buffer plus two wait queues. Receivers
 * only ever wait while it is empty, and senders only while it is full. */
#include "kernel.h"

#include <string.h>

#include "port.h"

static uint8_t *slot(rtos_queue_t *q, size_t index)
{
    return q->storage + (index % q->capacity) * q->item_size;
}

static void append(rtos_queue_t *q, const void *item)
{
    memcpy(slot(q, q->head + q->count), item, q->item_size);
    q->count++;
}

rtos_status_t rtos_queue_init(rtos_queue_t *queue, void *storage,
                              size_t item_size, size_t capacity)
{
    if (!queue || !storage || item_size == 0 || capacity == 0)
        return RTOS_ERR_PARAM;
    queue->storage = storage;
    queue->item_size = item_size;
    queue->capacity = capacity;
    queue->head = queue->count = 0;
    waitq_init(&queue->senders);
    waitq_init(&queue->receivers);
    return RTOS_OK;
}

rtos_status_t rtos_queue_send(rtos_queue_t *queue, const void *item,
                              rtos_tick_t timeout)
{
    if (!queue || !item || kernel_check_timeout(timeout) != RTOS_OK)
        return RTOS_ERR_PARAM;

    bool may_block = kernel_can_block();
    uint32_t key = port_enter_critical();
    rtos_task_t *receiver = waitq_first(&queue->receivers);
    if (receiver) {
        memcpy(receiver->transfer, item, queue->item_size);
        kernel_wake(receiver, RTOS_OK);
        kernel_reschedule();
        port_exit_critical(key);
        return RTOS_OK;
    }
    if (queue->count < queue->capacity) {
        append(queue, item);
        port_exit_critical(key);
        return RTOS_OK;
    }
    if (timeout == RTOS_NO_WAIT || !may_block) {
        port_exit_critical(key);
        return timeout == RTOS_NO_WAIT ? RTOS_TIMEOUT : RTOS_ERR_CONTEXT;
    }
    rtos_task_t *me = kernel_current;
    me->transfer = (void *)item; /* only read, by the receiver */
    kernel_block(&queue->senders, timeout);
    port_exit_critical(key);
    return (rtos_status_t)me->wait_result;
}

rtos_status_t rtos_queue_receive(rtos_queue_t *queue, void *item,
                                 rtos_tick_t timeout)
{
    if (!queue || !item || kernel_check_timeout(timeout) != RTOS_OK)
        return RTOS_ERR_PARAM;

    bool may_block = kernel_can_block();
    uint32_t key = port_enter_critical();
    if (queue->count > 0) {
        memcpy(item, slot(queue, queue->head), queue->item_size);
        queue->head = (queue->head + 1) % queue->capacity;
        queue->count--;
        rtos_task_t *sender = waitq_first(&queue->senders);
        if (sender) { /* there is room now: take its item in for it */
            append(queue, sender->transfer);
            kernel_wake(sender, RTOS_OK);
            kernel_reschedule();
        }
        port_exit_critical(key);
        return RTOS_OK;
    }
    if (timeout == RTOS_NO_WAIT || !may_block) {
        port_exit_critical(key);
        return timeout == RTOS_NO_WAIT ? RTOS_TIMEOUT : RTOS_ERR_CONTEXT;
    }
    rtos_task_t *me = kernel_current;
    me->transfer = item;
    kernel_block(&queue->receivers, timeout);
    port_exit_critical(key);
    return (rtos_status_t)me->wait_result;
}

size_t rtos_queue_count(const rtos_queue_t *queue)
{
    return queue->count;
}
