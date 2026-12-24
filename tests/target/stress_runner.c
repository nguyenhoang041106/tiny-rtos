/* Random work by six tasks while a hardware timer interrupts at random
 * moments and calls the kernel too. A lost lock or a switch at the wrong
 * instant breaks one of the invariants checked every tick, or crashes.
 *
 * tools/stress_test.py writes the settings into memory before the run; with
 * QEMU counting instructions, each seed repeats exactly. */
#include "kernel.h"
#include "target_check.h"

#define CONFIG        ((volatile const uint32_t *)0x20300000u)
#define SEED          (CONFIG[0])
#define MIN_PERIOD    (CONFIG[1]) /* timer period in CPU cycles */
#define PERIOD_SPAN   (CONFIG[2])
#define ROUNDS        (CONFIG[3]) /* ticks to run */

#define TIMER_CTRL    (*(volatile uint32_t *)0x40000000u)
#define TIMER_VALUE   (*(volatile uint32_t *)0x40000004u)
#define TIMER_RELOAD  (*(volatile uint32_t *)0x40000008u)
#define TIMER_CLEAR   (*(volatile uint32_t *)0x4000000Cu)
#define NVIC_ISER0    (*(volatile uint32_t *)0xE000E100u)
#define NVIC_IPR      ((volatile uint8_t *)0xE000E400u)
#define TIMER_IRQ     8

#define WORKERS       6
#define MUTEXES       4
#define OPERATIONS    40

static rtos_task_t workers[WORKERS], checker_task;
static uint32_t stacks[WORKERS][256], checker_stack[256];
static rtos_mutex_t mutexes[MUTEXES];
static rtos_sem_t sem;
static rtos_queue_t from_isr, between_tasks;
static uint32_t from_isr_storage[3], between_storage[2];
static uint32_t isr_random, sent, received, last_received, posts, takes,
    restarts;

static uint32_t random_next(uint32_t *x)
{
    *x ^= *x << 13;
    *x ^= *x >> 17;
    *x ^= *x << 5;
    return *x;
}

void TIMER0_Handler(void);
void TIMER0_Handler(void)
{
    TIMER_CLEAR = 1;
    uint32_t r = random_next(&isr_random), item;
    switch (r % 5) {
    case 0:
        if (rtos_sem_post(&sem) == RTOS_OK)
            posts++;
        break;
    case 1:
        item = sent + 1;
        if (rtos_queue_send(&from_isr, &item, RTOS_NO_WAIT) == RTOS_OK)
            sent = item;
        break;
    case 2: {
        rtos_task_t *w = &workers[(r >> 8) % WORKERS];
        if (w->state != RTOS_TASK_DONE)
            rtos_task_set_priority(w, 1 + (r >> 16) % 5);
        break;
    }
    case 3:
        if (rtos_sem_wait(&sem, RTOS_NO_WAIT) == RTOS_OK)
            takes++;
        break;
    default:
        rtos_queue_receive(&between_tasks, &item, RTOS_NO_WAIT);
        break;
    }
    TIMER_RELOAD = MIN_PERIOD + random_next(&isr_random) % PERIOD_SPAN;
}

static void worker(void *arg)
{
    unsigned me = (unsigned)(uintptr_t)arg;
    uint32_t x = SEED * 2654435761u + me + 1 + restarts * 7919u;
    unsigned held[MUTEXES], holding = 0;

    for (int n = 0; n < OPERATIONS; n++) {
        uint32_t r = random_next(&x), item;
        rtos_tick_t wait = (r >> 8) % 4 == 0 ? 5 : (r >> 12) % 4;
        switch (r % 10) {
        case 0:
        case 1: {
            /* Locks are taken in index order, so nothing can deadlock. */
            unsigned low = holding ? held[holding - 1] + 1 : 0;
            if (low == MUTEXES)
                break;
            unsigned k = low + (r >> 16) % (MUTEXES - low);
            rtos_tick_t lock_wait = (r >> 20) % 4 ? wait : RTOS_WAIT_FOREVER;
            if (rtos_mutex_lock(&mutexes[k], lock_wait) == RTOS_OK) {
                CHECK(mutexes[k].owner == &workers[me]);
                held[holding++] = k;
            }
            break;
        }
        case 2:
            if (holding)
                CHECK(rtos_mutex_unlock(&mutexes[held[--holding]]) == RTOS_OK);
            break;
        case 3:
            if (rtos_sem_wait(&sem, wait) == RTOS_OK) {
                uint32_t key = rtos_critical_enter();
                takes++;
                rtos_critical_exit(key);
            }
            break;
        case 4:
            if (rtos_queue_receive(&from_isr, &item, wait) == RTOS_OK) {
                uint32_t key = rtos_critical_enter();
                received++;
                if (item > last_received)
                    last_received = item;
                rtos_critical_exit(key);
            }
            break;
        case 5:
            item = r;
            rtos_queue_send(&between_tasks, &item, wait);
            break;
        case 6:
            rtos_delay((r >> 16) % 3);
            break;
        case 7:
            rtos_yield();
            break;
        default:
            for (volatile uint32_t spin = (r >> 16) % 4000; spin; spin--) {
            }
            break;
        }
    }
    while (holding)
        CHECK(rtos_mutex_unlock(&mutexes[held[--holding]]) == RTOS_OK);
}

/* Recomputes from scratch what inheritance keeps up to date step by step. */
static void verify(void)
{
    uint32_t key = rtos_critical_enter();
    unsigned due[WORKERS];
    for (int i = 0; i < WORKERS; i++)
        due[i] = workers[i].base_priority;
    for (bool changed = true; changed;) {
        changed = false;
        for (int k = 0; k < MUTEXES; k++) {
            const rtos_task_t *owner = mutexes[k].owner;
            if (!owner)
                continue;
            const rtos_node_t *head = &mutexes[k].waiters.head;
            for (const rtos_node_t *n = head->next; n != head; n = n->next) {
                unsigned waiter = due[n->owner - workers];
                if (waiter > due[owner - workers]) {
                    due[owner - workers] = waiter;
                    changed = true;
                }
            }
        }
    }
    for (int i = 0; i < WORKERS; i++) {
        const rtos_task_t *w = &workers[i];
        if (w->state == RTOS_TASK_DONE)
            continue;
        CHECK(w->priority == due[i]);
        if (w->state == RTOS_TASK_BLOCKED)
            CHECK(w->waiting_in != NULL);
        else
            CHECK(w->waiting_in == NULL && w->blocked_on == NULL);
    }
    CHECK(takes + sem.count <= posts);
    CHECK(received + rtos_queue_count(&from_isr) <= sent);
    CHECK(last_received <= sent);
    rtos_critical_exit(key);
}

static void start_worker(unsigned i)
{
    CHECK(rtos_task_create(&workers[i], "worker", worker, (void *)(uintptr_t)i,
                           1 + i % 4, stacks[i], 256) == RTOS_OK);
}

static void checker(void *arg)
{
    (void)arg;
    for (uint32_t round = 0; round < ROUNDS && !failures; round++) {
        rtos_delay(1);
        verify();
        for (unsigned i = 0; i < WORKERS; i++) {
            if (workers[i].state == RTOS_TASK_DONE) {
                restarts++;
                start_worker(i);
            }
        }
    }
    TIMER_CTRL = 0;
    say("restarts %lu posts %lu takes %lu items %lu/%lu\n",
        (unsigned long)restarts, (unsigned long)posts, (unsigned long)takes,
        (unsigned long)received, (unsigned long)sent);
    finish("stress");
}

int main(void)
{
    rtos_init();
    isr_random = SEED | 1u;
    for (int k = 0; k < MUTEXES; k++)
        rtos_mutex_init(&mutexes[k], RTOS_MUTEX_INHERIT);
    rtos_sem_init(&sem, 0, 4);
    rtos_queue_init(&from_isr, from_isr_storage, sizeof(uint32_t), 3);
    rtos_queue_init(&between_tasks, between_storage, sizeof(uint32_t), 2);
    rtos_task_create(&checker_task, "checker", checker, NULL, 7, checker_stack,
                     256);
    for (unsigned i = 0; i < WORKERS; i++)
        start_worker(i);

    NVIC_IPR[TIMER_IRQ] = 0xA0; /* a level that may call the kernel */
    NVIC_ISER0 = 1u << TIMER_IRQ;
    TIMER_RELOAD = MIN_PERIOD;
    TIMER_VALUE = MIN_PERIOD;
    TIMER_CTRL = 9; /* enable, with its interrupt */
    rtos_start();
    return 1;
}
