/* Kernel internals, shared between the kernel files, the port and the tests.
 * Functions here expect to be called inside a critical section unless noted. */
#ifndef KERNEL_H
#define KERNEL_H

#include "rtos.h"

/* Words at the bottom of each stack that no code may touch. */
#define KERNEL_GUARD_WORDS 8u

extern rtos_task_t *volatile kernel_current;

/* Called by the port. */
void kernel_tick(void);   /* from the tick interrupt; locks itself */
void kernel_switch(void); /* from the context switch, interrupts masked */

/* Scheduler services used by the synchronisation objects. */
bool kernel_can_block(void);
/* Takes the running task off the CPU until woken or until timeout ticks pass.
 * The switch happens when the critical section ends; then the running task's
 * wait_result says why it woke. */
void kernel_block(rtos_waitq_t *queue, rtos_tick_t timeout);
/* Makes a waiting or sleeping task ready. */
void kernel_wake(rtos_task_t *task, rtos_status_t result);
void kernel_set_effective_priority(rtos_task_t *task, unsigned priority);
void kernel_reschedule(void); /* request a switch if it is due */
/* Recomputes a task's effective priority and follows the chain of mutex
 * owners for as long as something changes. */
void kernel_update_priority(rtos_task_t *task);
/* A task stopped waiting for its mutex without getting it. */
void kernel_abandon_mutex(rtos_task_t *task);
void kernel_panic(const char *message);
/* RTOS_OK if a call that may wait for timeout is allowed to be made at all. */
rtos_status_t kernel_check_timeout(rtos_tick_t timeout);

void kernel_trace(rtos_event_t type, const rtos_task_t *task, uint8_t value);
void kernel_trace_reset(void);

/* Wait queues. */
void waitq_init(rtos_waitq_t *queue);
rtos_task_t *waitq_first(const rtos_waitq_t *queue);
void waitq_insert(rtos_waitq_t *queue, rtos_task_t *task);
void waitq_remove(rtos_task_t *task);

/* For tests and the shell. */
rtos_task_t *kernel_first_task(void); /* then follow next_all */
void kernel_set_ticks(rtos_tick_t ticks); /* before rtos_start only */

#endif
