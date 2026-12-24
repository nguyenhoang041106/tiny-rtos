/* tiny-rtos public API.
 *
 * All memory is supplied by the caller: task stacks and every object. A larger
 * priority number is more urgent; 0 belongs to the idle task. */
#ifndef RTOS_H
#define RTOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RTOS_PRIORITIES      32u
#define RTOS_TICK_HZ         1000u
#define RTOS_NO_WAIT         0u
#define RTOS_WAIT_FOREVER    0xFFFFFFFFu
#define RTOS_MAX_TIMEOUT     0x7FFFFFFFu
#define RTOS_MIN_STACK_WORDS 64u

typedef uint32_t rtos_tick_t;

typedef enum {
    RTOS_OK = 0,
    RTOS_TIMEOUT,      /* gave up waiting */
    RTOS_ERR_PARAM,    /* bad argument */
    RTOS_ERR_CONTEXT,  /* not allowed here (interrupt, critical section, ...) */
    RTOS_ERR_OWNER,    /* caller does not own the mutex */
    RTOS_ERR_DEADLOCK, /* waiting would deadlock */
    RTOS_ERR_FULL,     /* semaphore already at its maximum */
} rtos_status_t;

typedef enum {
    RTOS_TASK_UNUSED = 0,
    RTOS_TASK_READY, /* includes the running task */
    RTOS_TASK_SLEEPING,
    RTOS_TASK_BLOCKED,
    RTOS_TASK_DONE,
} rtos_task_state_t;

struct rtos_task;

/* Link in a circular doubly linked list. The list head has owner == NULL. */
typedef struct rtos_node {
    struct rtos_node *prev, *next;
    struct rtos_task *owner;
} rtos_node_t;

/* Tasks waiting for one thing, most urgent first. */
typedef struct rtos_waitq {
    rtos_node_t head;
} rtos_waitq_t;

typedef struct rtos_task {
    void *sp;              /* must stay first: the context switch uses it */
    rtos_node_t run_node;  /* in a ready list or in the timeout list */
    rtos_node_t wait_node; /* in the wait queue of an object */
    struct rtos_task *next_all;
    const char *name;
    uint32_t *stack;
    size_t stack_words;
    uint8_t base_priority;
    uint8_t priority; /* effective: may be raised by inheritance */
    uint8_t state;    /* rtos_task_state_t */
    uint8_t wait_result;
    uint8_t id; /* creation order, used in traces */
    rtos_tick_t wake_tick;
    rtos_waitq_t *waiting_in;
    void *transfer;     /* item being sent or received through a queue */
    struct rtos_mutex *blocked_on; /* mutex this task is waiting for */
    struct rtos_mutex *held;       /* mutexes this task owns */
    uint32_t run_ticks; /* ticks that arrived while this task was running */
    uint32_t switches;  /* times it was switched in */
} rtos_task_t;

typedef struct {
    uint32_t count, max;
    rtos_waitq_t waiters;
} rtos_sem_t;

typedef struct {
    uint8_t *storage;
    size_t item_size, capacity, head, count;
    rtos_waitq_t senders, receivers;
} rtos_queue_t;

typedef enum {
    RTOS_MUTEX_INHERIT = 0, /* the owner inherits its waiters' priority */
    RTOS_MUTEX_NO_INHERIT,  /* only to demonstrate priority inversion */
} rtos_mutex_protocol_t;

typedef struct rtos_mutex {
    rtos_task_t *owner;
    struct rtos_mutex *next_held;
    rtos_waitq_t waiters;
    bool inherits;
} rtos_mutex_t;

/* Kernel. Call rtos_init(), create tasks, then rtos_start(). */
void rtos_init(void);
void rtos_start(void);
rtos_tick_t rtos_now(void);

/* Critical sections nest. */
uint32_t rtos_critical_enter(void);
void rtos_critical_exit(uint32_t key);

/* Tasks. The control block and stack must outlive the task. */
rtos_status_t rtos_task_create(rtos_task_t *task, const char *name,
                               void (*entry)(void *), void *arg,
                               unsigned priority, uint32_t *stack,
                               size_t stack_words);
rtos_task_t *rtos_self(void);
void rtos_task_exit(void); /* also what returning from the entry does */
/* The kernel keeps a finished task, to list it, until it is created again or
 * released. Only after releasing it may its block and stack be used for
 * anything else. */
rtos_status_t rtos_task_release(rtos_task_t *task);
rtos_status_t rtos_task_set_priority(rtos_task_t *task, unsigned priority);
void rtos_yield(void);
rtos_status_t rtos_delay(rtos_tick_t ticks);
/* Sleeps until *last + period, then advances *last. Returns RTOS_TIMEOUT
 * without sleeping if that moment has already passed. */
rtos_status_t rtos_delay_until(rtos_tick_t *last, rtos_tick_t period);

/* A copy of each task's state, in creation order. Returns how many. */
typedef struct {
    const char *name;
    uint8_t id, state, priority, base_priority;
    uint32_t run_ticks, switches;
    size_t stack_words, stack_unused;
} rtos_task_info_t;
size_t rtos_task_list(rtos_task_info_t *out, size_t max);

/* Event trace into a caller's buffer. It stops filling when full. */
typedef enum {
    RTOS_EV_RUN = 1, /* switched in */
    RTOS_EV_READY,   /* woken or created; value: priority */
    RTOS_EV_SLEEP,
    RTOS_EV_BLOCK,   /* waiting for an object */
    RTOS_EV_PRIO,    /* effective priority changed; value: new priority */
    RTOS_EV_EXIT,
    RTOS_EV_MARK,    /* from rtos_trace_mark; value: the mark */
} rtos_event_t;

typedef struct {
    uint32_t tick;
    uint8_t type, task, value;
} rtos_trace_event_t;

void rtos_trace_start(rtos_trace_event_t *buffer, size_t capacity);
/* Returns the number stored; *dropped gets the number that did not fit. */
size_t rtos_trace_stop(size_t *dropped);
void rtos_trace_mark(uint8_t value);

/* Kernel objects and task stacks must be static or global: rtos_start reuses
 * the stack main() runs on, so its locals do not survive.
 *
 * An interrupt handler may call the kernel only if its NVIC priority value is
 * 0x80 or larger. The reset value is 0, which is too urgent: set it first.
 *
 * Every timeout is in ticks: RTOS_NO_WAIT, a count up to RTOS_MAX_TIMEOUT, or
 * RTOS_WAIT_FOREVER. Interrupt handlers may call anything here that does not
 * have to wait; a call that would have to returns RTOS_ERR_CONTEXT. */

/* Counting semaphore. Anyone may post it, so it has no owner. */
rtos_status_t rtos_sem_init(rtos_sem_t *sem, uint32_t initial, uint32_t max);
rtos_status_t rtos_sem_wait(rtos_sem_t *sem, rtos_tick_t timeout);
rtos_status_t rtos_sem_post(rtos_sem_t *sem);

/* Fixed-size message queue. storage holds item_size * capacity bytes. Items
 * are copied in with interrupts masked, so keep them small. */
rtos_status_t rtos_queue_init(rtos_queue_t *queue, void *storage,
                              size_t item_size, size_t capacity);
rtos_status_t rtos_queue_send(rtos_queue_t *queue, const void *item,
                              rtos_tick_t timeout);
rtos_status_t rtos_queue_receive(rtos_queue_t *queue, void *item,
                                 rtos_tick_t timeout);
size_t rtos_queue_count(const rtos_queue_t *queue);

/* Mutex. Owned by a task, so not usable from interrupt handlers. Locking one
 * you already hold, or one that would close a cycle of tasks waiting on each
 * other, returns RTOS_ERR_DEADLOCK. */
rtos_status_t rtos_mutex_init(rtos_mutex_t *mutex,
                              rtos_mutex_protocol_t protocol);
rtos_status_t rtos_mutex_lock(rtos_mutex_t *mutex, rtos_tick_t timeout);
rtos_status_t rtos_mutex_unlock(rtos_mutex_t *mutex);

#endif
