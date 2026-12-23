/* Records scheduling events so a demo or tool can draw what happened. Events
 * that do not fit are counted, so a short trace never looks complete. */
#include "kernel.h"
#include "port.h"

static rtos_trace_event_t *events;
static size_t capacity, used, lost;

void kernel_trace_reset(void)
{
    events = NULL;
    capacity = used = lost = 0;
}

void kernel_trace(rtos_event_t type, const rtos_task_t *task, uint8_t value)
{
    if (!events)
        return;
    if (used == capacity) {
        lost++;
        return;
    }
    events[used++] = (rtos_trace_event_t){
        .tick = rtos_now(),
        .type = (uint8_t)type,
        .task = task->id,
        .value = value,
    };
}

void rtos_trace_start(rtos_trace_event_t *buffer, size_t size)
{
    uint32_t key = port_enter_critical();
    events = buffer;
    capacity = size;
    used = lost = 0;
    port_exit_critical(key);
}

size_t rtos_trace_stop(size_t *dropped)
{
    uint32_t key = port_enter_critical();
    events = NULL;
    if (dropped)
        *dropped = lost;
    size_t n = used;
    port_exit_critical(key);
    return n;
}

void rtos_trace_mark(uint8_t value)
{
    uint32_t key = port_enter_critical();
    if (kernel_current)
        kernel_trace(RTOS_EV_MARK, kernel_current, value);
    port_exit_critical(key);
}
