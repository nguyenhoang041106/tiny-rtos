/* Semaphores and queues. In the fake port a blocking call returns straight
 * away; why a task woke is read later from its wait_result. */
#include "check.h"
#include "fake_port.h"
#include "kernel.h"

#define STACK 64

static rtos_task_t low, mid1, mid2, high;
static uint32_t s0[STACK], s1[STACK], s2[STACK], s3[STACK];

static void body(void *arg)
{
    (void)arg;
}

static void spawn(rtos_task_t *t, unsigned prio, uint32_t *stack)
{
    CHECK_EQ(rtos_task_create(t, "t", body, NULL, prio, stack, STACK), RTOS_OK);
}

static void four_tasks(void)
{
    fake_reset();
    spawn(&low, 1, s0);
    spawn(&mid1, 2, s1);
    spawn(&mid2, 2, s2);
    spawn(&high, 3, s3);
    rtos_start();
}

/* ---- semaphores ---- */

static void count_is_used_then_refused(void)
{
    four_tasks();
    rtos_sem_t s;
    CHECK_EQ(rtos_sem_init(&s, 2, 2), RTOS_OK);
    CHECK_EQ(rtos_sem_wait(&s, RTOS_NO_WAIT), RTOS_OK);
    CHECK_EQ(rtos_sem_wait(&s, RTOS_NO_WAIT), RTOS_OK);
    CHECK_EQ(rtos_sem_wait(&s, RTOS_NO_WAIT), RTOS_TIMEOUT);
    CHECK_EQ(rtos_sem_post(&s), RTOS_OK);
    CHECK_EQ(rtos_sem_post(&s), RTOS_OK);
    CHECK_EQ(rtos_sem_post(&s), RTOS_ERR_FULL);
    CHECK_EQ(rtos_sem_init(&s, 3, 2), RTOS_ERR_PARAM);
    CHECK_EQ(rtos_sem_init(&s, 0, 0), RTOS_ERR_PARAM);
}

static void waiters_are_served_by_priority_then_arrival(void)
{
    four_tasks();
    rtos_sem_t s;
    rtos_sem_init(&s, 0, 10);
    /* Make the arrival order mid2, mid1, high, low. */
    rtos_delay(2);                              /* high sleeps */
    rtos_yield();                               /* mid2 before mid1 */
    CHECK(rtos_self() == &mid2);
    rtos_sem_wait(&s, RTOS_WAIT_FOREVER);       /* mid2 */
    rtos_sem_wait(&s, RTOS_WAIT_FOREVER);       /* mid1 */
    CHECK(rtos_self() == &low);
    fake_tick(2);
    CHECK(rtos_self() == &high);
    rtos_sem_wait(&s, RTOS_WAIT_FOREVER);       /* high */
    rtos_sem_wait(&s, RTOS_WAIT_FOREVER);       /* low */

    rtos_task_t *expect[] = { &high, &mid2, &mid1, &low };
    for (int i = 0; i < 4; i++) {
        fake_isr_begin();
        CHECK_EQ(rtos_sem_post(&s), RTOS_OK);
        CHECK_EQ(expect[i]->state, RTOS_TASK_READY);
        CHECK_EQ(expect[i]->wait_result, RTOS_OK);
        fake_isr_end();
    }
    CHECK_EQ(s.count, 0); /* each post was handed over, not stored */
}

static void wait_times_out_and_leaves_the_queue(void)
{
    four_tasks();
    rtos_sem_t s;
    rtos_sem_init(&s, 0, 10);
    rtos_sem_wait(&s, 3);
    CHECK_EQ(high.state, RTOS_TASK_BLOCKED);
    fake_tick(3);
    CHECK(rtos_self() == &high);
    CHECK_EQ(high.wait_result, RTOS_TIMEOUT);
    rtos_sem_post(&s);
    CHECK_EQ(s.count, 1);
}

static void a_post_cancels_the_timeout(void)
{
    four_tasks();
    rtos_sem_t s;
    rtos_sem_init(&s, 0, 10);
    rtos_sem_wait(&s, 3);
    rtos_sem_post(&s); /* as mid1 */
    CHECK(rtos_self() == &high);
    CHECK_EQ(high.wait_result, RTOS_OK);
    rtos_delay(100);
    fake_tick(10); /* the old timeout must not wake it */
    CHECK_EQ(high.state, RTOS_TASK_SLEEPING);
}

static void a_post_from_an_interrupt_switches_on_the_way_out(void)
{
    four_tasks();
    rtos_sem_t s;
    rtos_sem_init(&s, 0, 1);
    rtos_sem_wait(&s, RTOS_WAIT_FOREVER);
    CHECK(rtos_self() == &mid1);
    fake_isr_begin();
    rtos_sem_post(&s);
    CHECK(rtos_self() == &mid1); /* not while the handler runs */
    fake_isr_end();
    CHECK(rtos_self() == &high);
}

static void blocking_where_it_is_not_allowed_is_refused(void)
{
    four_tasks();
    rtos_sem_t s;
    rtos_sem_init(&s, 0, 1);
    fake_isr_begin();
    CHECK_EQ(rtos_sem_wait(&s, 5), RTOS_ERR_CONTEXT);
    CHECK_EQ(rtos_sem_wait(&s, RTOS_NO_WAIT), RTOS_TIMEOUT);
    fake_isr_end();
    uint32_t key = rtos_critical_enter();
    CHECK_EQ(rtos_sem_wait(&s, 5), RTOS_ERR_CONTEXT);
    rtos_critical_exit(key);
    CHECK_EQ(rtos_sem_wait(&s, 0x80000000u), RTOS_ERR_PARAM);
    CHECK(rtos_self() == &high);
}

/* ---- queues ---- */

static void items_come_out_in_order_around_the_ring(void)
{
    four_tasks();
    rtos_queue_t q;
    uint32_t store[3], out;
    CHECK_EQ(rtos_queue_init(&q, store, sizeof store[0], 3), RTOS_OK);
    uint32_t next_in = 100, next_out = 100;
    for (int round = 0; round < 20; round++) {
        int burst = 1 + round % 3;
        for (int i = 0; i < burst; i++, next_in++)
            CHECK_EQ(rtos_queue_send(&q, &next_in, RTOS_NO_WAIT), RTOS_OK);
        CHECK_EQ(rtos_queue_count(&q), burst);
        for (int i = 0; i < burst; i++, next_out++) {
            CHECK_EQ(rtos_queue_receive(&q, &out, RTOS_NO_WAIT), RTOS_OK);
            CHECK_EQ(out, next_out);
        }
    }
    CHECK_EQ(rtos_queue_receive(&q, &out, RTOS_NO_WAIT), RTOS_TIMEOUT);
}

static void a_waiting_receiver_gets_the_item_directly(void)
{
    four_tasks();
    rtos_queue_t q;
    uint32_t store[2], got = 0, value = 7;
    rtos_queue_init(&q, store, sizeof store[0], 2);
    rtos_queue_receive(&q, &got, RTOS_WAIT_FOREVER); /* high waits */
    CHECK_EQ(rtos_queue_send(&q, &value, RTOS_NO_WAIT), RTOS_OK);
    CHECK(rtos_self() == &high);
    CHECK_EQ(got, 7);
    CHECK_EQ(high.wait_result, RTOS_OK);
    CHECK_EQ(rtos_queue_count(&q), 0);
}

static void a_waiting_sender_is_let_in_behind_older_items(void)
{
    four_tasks();
    rtos_queue_t q;
    uint32_t store[2], out, a = 1, b = 2, c = 3;
    rtos_queue_init(&q, store, sizeof store[0], 2);
    rtos_queue_send(&q, &a, RTOS_NO_WAIT);
    rtos_queue_send(&q, &b, RTOS_NO_WAIT);
    CHECK_EQ(rtos_queue_send(&q, &c, RTOS_NO_WAIT), RTOS_TIMEOUT);
    rtos_queue_send(&q, &c, RTOS_WAIT_FOREVER); /* high waits */
    CHECK_EQ(rtos_queue_receive(&q, &out, RTOS_NO_WAIT), RTOS_OK);
    CHECK_EQ(out, 1);
    CHECK_EQ(high.wait_result, RTOS_OK);
    CHECK_EQ(rtos_queue_count(&q), 2);
    rtos_queue_receive(&q, &out, RTOS_NO_WAIT);
    CHECK_EQ(out, 2);
    rtos_queue_receive(&q, &out, RTOS_NO_WAIT);
    CHECK_EQ(out, 3);
}

static void a_send_that_times_out_leaves_nothing_behind(void)
{
    four_tasks();
    rtos_queue_t q;
    uint32_t store[1], out, a = 1, b = 2;
    rtos_queue_init(&q, store, sizeof store[0], 1);
    rtos_queue_send(&q, &a, RTOS_NO_WAIT);
    rtos_queue_send(&q, &b, 4);
    fake_tick(4);
    CHECK_EQ(high.wait_result, RTOS_TIMEOUT);
    rtos_queue_receive(&q, &out, RTOS_NO_WAIT);
    CHECK_EQ(out, 1);
    CHECK_EQ(rtos_queue_receive(&q, &out, RTOS_NO_WAIT), RTOS_TIMEOUT);
}

static void queue_arguments_are_checked(void)
{
    four_tasks();
    rtos_queue_t q;
    uint8_t store[4];
    CHECK_EQ(rtos_queue_init(&q, store, 0, 4), RTOS_ERR_PARAM);
    CHECK_EQ(rtos_queue_init(&q, store, 1, 0), RTOS_ERR_PARAM);
    CHECK_EQ(rtos_queue_init(&q, NULL, 1, 4), RTOS_ERR_PARAM);
    rtos_queue_init(&q, store, 1, 4);
    CHECK_EQ(rtos_queue_send(&q, NULL, RTOS_NO_WAIT), RTOS_ERR_PARAM);
    CHECK_EQ(rtos_queue_receive(&q, NULL, RTOS_NO_WAIT), RTOS_ERR_PARAM);
}

int main(void)
{
    RUN(count_is_used_then_refused);
    RUN(waiters_are_served_by_priority_then_arrival);
    RUN(wait_times_out_and_leaves_the_queue);
    RUN(a_post_cancels_the_timeout);
    RUN(a_post_from_an_interrupt_switches_on_the_way_out);
    RUN(blocking_where_it_is_not_allowed_is_refused);
    RUN(items_come_out_in_order_around_the_ring);
    RUN(a_waiting_receiver_gets_the_item_directly);
    RUN(a_waiting_sender_is_let_in_behind_older_items);
    RUN(a_send_that_times_out_leaves_nothing_behind);
    RUN(queue_arguments_are_checked);
    return CHECK_SUMMARY();
}
