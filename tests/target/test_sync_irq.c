/* Queues between tasks of different priorities, and a real interrupt posting a
 * semaphore. */
#include "target_check.h"

#define NVIC_ISER0    (*(volatile uint32_t *)0xE000E100u)
#define NVIC_ISPR0    (*(volatile uint32_t *)0xE000E200u)
#define NVIC_IPR      ((volatile uint8_t *)0xE000E400u)
#define TEST_IRQ      6
#define N             2000u

static uint32_t stacks[4][256];
static rtos_task_t tasks[4];
static rtos_queue_t queue;
static uint32_t storage[4];
static rtos_sem_t irq_sem, done;
static volatile uint32_t isr_count, woken, sum[2], received[2], isr_status_bad;

void IRQ6_Handler(void);
void IRQ6_Handler(void)
{
    isr_count++;
    if (rtos_sem_post(&irq_sem) != RTOS_OK)
        isr_status_bad++;
    /* The post went straight to the waiter, so this would have to block. */
    if (rtos_sem_wait(&irq_sem, 10) != RTOS_ERR_CONTEXT)
        isr_status_bad++;
}

static void irq_waiter(void *arg)
{
    (void)arg;
    for (;;) {
        rtos_sem_wait(&irq_sem, RTOS_WAIT_FOREVER);
        woken++;
    }
}

static void consumer(void *arg)
{
    unsigned i = (unsigned)(uintptr_t)arg;
    uint32_t item, last = 0;
    for (;;) {
        if (rtos_queue_receive(&queue, &item, 20) != RTOS_OK)
            break;
        CHECK(item > last); /* each consumer sees items in order */
        last = item;
        sum[i] += item;
        received[i]++;
        if (i == 0 && item % 100 == 0)
            rtos_delay(1); /* let the other one take a turn */
    }
    rtos_sem_post(&done);
}

static void producer(void *arg)
{
    (void)arg;
    for (uint32_t i = 1; i <= N; i++)
        CHECK(rtos_queue_send(&queue, &i, RTOS_WAIT_FOREVER) == RTOS_OK);

    /* Independent check: 1 + 2 + ... + N. */
    rtos_sem_wait(&done, RTOS_WAIT_FOREVER);
    rtos_sem_wait(&done, RTOS_WAIT_FOREVER);
    CHECK(sum[0] + sum[1] == N * (N + 1) / 2);
    CHECK(received[0] + received[1] == N);

    NVIC_IPR[TEST_IRQ] = 0xA0; /* a level that may call the kernel */
    NVIC_ISER0 = 1u << TEST_IRQ;
    for (uint32_t i = 1; i <= 100; i++) {
        NVIC_ISPR0 = 1u << TEST_IRQ;
        __asm volatile("dsb\nisb");
        /* The waiter outranks us, so it has already run. */
        CHECK(isr_count == i);
        CHECK(woken == i);
    }

    uint32_t key = rtos_critical_enter();
    NVIC_ISPR0 = 1u << TEST_IRQ;
    __asm volatile("dsb\nisb");
    CHECK(isr_count == 100); /* held off by the critical section */
    rtos_critical_exit(key);
    CHECK(isr_count == 101);
    CHECK(woken == 101);
    CHECK(isr_status_bad == 0);

    /* A critical section never lowers a mask the caller had set higher. */
    uint32_t inside, after;
    __asm volatile("msr basepri, %0" : : "r"(0x40u));
    key = rtos_critical_enter();
    __asm volatile("mrs %0, basepri" : "=r"(inside));
    rtos_critical_exit(key);
    __asm volatile("mrs %0, basepri" : "=r"(after));
    __asm volatile("msr basepri, %0" : : "r"(0u));
    CHECK(inside == 0x40u && after == 0x40u);

    /* With every interrupt off, a call that would have to wait is refused. */
    __asm volatile("cpsid i");
    rtos_status_t status = rtos_delay(1);
    __asm volatile("cpsie i");
    CHECK(status == RTOS_ERR_CONTEXT);

    say("sum %lu\n", (unsigned long)(sum[0] + sum[1]));
    finish("sync_irq");
}

int main(void)
{
    rtos_init();
    rtos_queue_init(&queue, storage, sizeof storage[0], 4);
    rtos_sem_init(&irq_sem, 0, 10);
    rtos_sem_init(&done, 0, 2);
    rtos_task_create(&tasks[0], "waiter", irq_waiter, NULL, 4, stacks[0], 256);
    rtos_task_create(&tasks[1], "prod", producer, NULL, 2, stacks[1], 256);
    rtos_task_create(&tasks[2], "con-hi", consumer, (void *)0, 3, stacks[2], 256);
    rtos_task_create(&tasks[3], "con-lo", consumer, (void *)1, 1, stacks[3], 256);
    rtos_start();
    return 1;
}
