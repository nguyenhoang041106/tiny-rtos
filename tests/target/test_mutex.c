/* Four time-sliced tasks add to one counter with a deliberately slow read,
 * modify, write. Without the mutex increments get lost; with it none do. */
#include "target_check.h"

#define TASKS 4
#define EACH  300u

static uint32_t stacks[TASKS + 1][256];
static rtos_task_t tasks[TASKS + 1];
static rtos_mutex_t lock;
static rtos_sem_t done;
static volatile uint32_t counter;
static volatile int use_lock;

static void spin(volatile uint32_t n)
{
    while (n--) {
    }
}

static void adder(void *arg)
{
    (void)arg;
    for (uint32_t i = 0; i < EACH; i++) {
        if (use_lock)
            CHECK(rtos_mutex_lock(&lock, RTOS_WAIT_FOREVER) == RTOS_OK);
        uint32_t v = counter;
        spin(2000);
        counter = v + 1;
        if (use_lock)
            CHECK(rtos_mutex_unlock(&lock) == RTOS_OK);
    }
    rtos_sem_post(&done);
}

static void run_round(int locked)
{
    counter = 0;
    use_lock = locked;
    for (int i = 0; i < TASKS; i++)
        rtos_task_create(&tasks[i], "add", adder, NULL, 2, stacks[i], 256);
    for (int i = 0; i < TASKS; i++)
        rtos_sem_wait(&done, RTOS_WAIT_FOREVER);
    rtos_delay(2); /* let the last task finish returning */
}

static void checker(void *arg)
{
    (void)arg;
    run_round(0);
    say("without mutex: %lu of %lu\n", (unsigned long)counter,
        (unsigned long)(TASKS * EACH));
    CHECK(counter < TASKS * EACH); /* the race is real */
    run_round(1);
    say("with mutex:    %lu of %lu\n", (unsigned long)counter,
        (unsigned long)(TASKS * EACH));
    CHECK(counter == TASKS * EACH);
    finish("mutex");
}

int main(void)
{
    rtos_init();
    rtos_mutex_init(&lock, RTOS_MUTEX_INHERIT);
    rtos_sem_init(&done, 0, TASKS);
    rtos_task_create(&tasks[TASKS], "check", checker, NULL, 3, stacks[TASKS], 256);
    rtos_start();
    return 1;
}
