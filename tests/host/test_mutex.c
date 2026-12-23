/* Mutexes and priority inheritance. Tasks are created one at a time: each new,
 * more urgent one preempts, and the test then acts as it. */
#include "check.h"
#include "fake_port.h"
#include "kernel.h"

#define STACK 64

static rtos_task_t low, mid, high, top;
static uint32_t s0[STACK], s1[STACK], s2[STACK], s3[STACK];
static rtos_mutex_t m1, m2, m3;

static void body(void *arg)
{
    (void)arg;
}

static void spawn(rtos_task_t *t, unsigned prio, uint32_t *stack)
{
    CHECK_EQ(rtos_task_create(t, "t", body, NULL, prio, stack, STACK), RTOS_OK);
}

static void only_low(rtos_mutex_protocol_t protocol)
{
    fake_reset();
    rtos_mutex_init(&m1, protocol);
    rtos_mutex_init(&m2, protocol);
    rtos_mutex_init(&m3, protocol);
    spawn(&low, 1, s0);
    rtos_start();
}

static void only_the_owner_may_unlock(void)
{
    only_low(RTOS_MUTEX_INHERIT);
    CHECK_EQ(rtos_mutex_unlock(&m1), RTOS_ERR_OWNER);
    CHECK_EQ(rtos_mutex_lock(&m1, RTOS_NO_WAIT), RTOS_OK);
    CHECK_EQ(rtos_mutex_lock(&m1, RTOS_NO_WAIT), RTOS_ERR_DEADLOCK);
    spawn(&high, 3, s2);
    CHECK_EQ(rtos_mutex_unlock(&m1), RTOS_ERR_OWNER);
    CHECK_EQ(rtos_mutex_lock(&m1, RTOS_NO_WAIT), RTOS_TIMEOUT);
    fake_isr_begin();
    CHECK_EQ(rtos_mutex_lock(&m1, RTOS_NO_WAIT), RTOS_ERR_CONTEXT);
    CHECK_EQ(rtos_mutex_unlock(&m1), RTOS_ERR_CONTEXT);
    fake_isr_end();
    CHECK(m1.owner == &low);
    CHECK_EQ(low.priority, 1); /* a refused attempt boosts nothing */
}

static void owner_inherits_until_it_unlocks(void)
{
    only_low(RTOS_MUTEX_INHERIT);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    spawn(&high, 3, s2);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    CHECK(rtos_self() == &low);
    CHECK_EQ(low.priority, 3);
    spawn(&mid, 2, s1); /* must not get in the way now */
    CHECK(rtos_self() == &low);
    CHECK_EQ(rtos_mutex_unlock(&m1), RTOS_OK);
    CHECK(rtos_self() == &high);
    CHECK_EQ(low.priority, 1);
    CHECK(m1.owner == &high);
    CHECK_EQ(high.wait_result, RTOS_OK);
}

static void without_inheritance_a_middle_task_takes_over(void)
{
    only_low(RTOS_MUTEX_NO_INHERIT);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    spawn(&high, 3, s2);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    CHECK_EQ(low.priority, 1);
    spawn(&mid, 2, s1);
    CHECK(rtos_self() == &mid); /* priority inversion */
}

/* low holds m1; mid holds m2 and waits for m1; high waits for m2. */
static void build_chain(rtos_tick_t high_timeout)
{
    only_low(RTOS_MUTEX_INHERIT);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    spawn(&mid, 2, s1);
    rtos_mutex_lock(&m2, RTOS_WAIT_FOREVER);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    CHECK_EQ(low.priority, 2);
    spawn(&high, 3, s2);
    rtos_mutex_lock(&m2, high_timeout);
}

static void inheritance_follows_the_chain_of_owners(void)
{
    build_chain(RTOS_WAIT_FOREVER);
    CHECK(rtos_self() == &low);
    CHECK_EQ(mid.priority, 3);
    CHECK_EQ(low.priority, 3);
    rtos_mutex_unlock(&m1);
    CHECK(rtos_self() == &mid);
    CHECK_EQ(low.priority, 1);
    CHECK_EQ(mid.priority, 3);
    rtos_mutex_unlock(&m1);
    rtos_mutex_unlock(&m2);
    CHECK(rtos_self() == &high);
    CHECK_EQ(mid.priority, 2);
}

static void giving_up_takes_the_boost_back_down_the_chain(void)
{
    build_chain(5);
    CHECK_EQ(low.priority, 3);
    fake_tick(5);
    CHECK(rtos_self() == &high);
    CHECK_EQ(high.wait_result, RTOS_TIMEOUT);
    CHECK_EQ(mid.priority, 2);
    CHECK_EQ(low.priority, 2); /* mid still waits for low */
}

static void two_waiters(void)
{
    only_low(RTOS_MUTEX_INHERIT);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    rtos_mutex_lock(&m2, RTOS_WAIT_FOREVER);
    spawn(&mid, 2, s1);
    rtos_mutex_lock(&m2, RTOS_WAIT_FOREVER);
    spawn(&high, 3, s2);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    CHECK_EQ(low.priority, 3);
}

static void releasing_one_of_two_keeps_what_the_other_needs(void)
{
    two_waiters();
    rtos_mutex_unlock(&m1); /* high's mutex: drop to mid's level */
    CHECK(rtos_self() == &high);
    CHECK_EQ(low.priority, 2);
    rtos_delay(100);
    CHECK(rtos_self() == &low);
    rtos_mutex_unlock(&m2);
    CHECK_EQ(low.priority, 1);
    CHECK(rtos_self() == &mid);
}

static void release_order_does_not_matter(void)
{
    two_waiters();
    rtos_mutex_unlock(&m2); /* mid's mutex: high still needs the boost */
    CHECK_EQ(low.priority, 3);
    CHECK(rtos_self() == &low);
    rtos_mutex_unlock(&m1);
    CHECK_EQ(low.priority, 1);
    CHECK(rtos_self() == &high);
}

static void a_cycle_of_owners_is_refused(void)
{
    only_low(RTOS_MUTEX_INHERIT);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    spawn(&mid, 2, s1);
    rtos_mutex_lock(&m2, RTOS_WAIT_FOREVER);
    spawn(&high, 3, s2);
    rtos_mutex_lock(&m3, RTOS_WAIT_FOREVER);
    rtos_mutex_lock(&m2, RTOS_WAIT_FOREVER); /* high -> mid */
    CHECK(rtos_self() == &mid);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER); /* mid -> low */
    CHECK(rtos_self() == &low);
    CHECK_EQ(rtos_mutex_lock(&m3, RTOS_WAIT_FOREVER), RTOS_ERR_DEADLOCK);
    CHECK(rtos_self() == &low);
    CHECK_EQ(low.priority, 3);
}

static void changing_priorities_keeps_inheritance_right(void)
{
    only_low(RTOS_MUTEX_INHERIT);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    spawn(&mid, 2, s1);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    CHECK_EQ(low.priority, 2);
    rtos_task_set_priority(&mid, 4); /* the waiter gets more urgent */
    CHECK_EQ(low.priority, 4);
    rtos_task_set_priority(&mid, 2);
    CHECK_EQ(low.priority, 2);
    rtos_task_set_priority(&low, 5); /* own priority above the inherited */
    CHECK_EQ(low.priority, 5);
    rtos_task_set_priority(&low, 1); /* and back: the inherited one holds */
    CHECK_EQ(low.priority, 2);
}

static void a_more_urgent_waiter_overtakes_in_the_queue(void)
{
    only_low(RTOS_MUTEX_INHERIT);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    spawn(&mid, 2, s1);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    spawn(&high, 3, s2);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    rtos_task_set_priority(&mid, 4);
    rtos_mutex_unlock(&m1);
    CHECK(m1.owner == &mid);
    CHECK(rtos_self() == &mid);
}

static void exiting_with_a_mutex_is_reported(void)
{
    only_low(RTOS_MUTEX_INHERIT);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    rtos_task_exit();
    CHECK_EQ(fake_panics, 1);
}

static void a_timeout_after_the_unlock_changes_nothing(void)
{
    only_low(RTOS_MUTEX_INHERIT);
    rtos_mutex_lock(&m1, RTOS_WAIT_FOREVER);
    spawn(&top, 4, s3);
    rtos_mutex_lock(&m1, 5);
    rtos_mutex_unlock(&m1); /* as low */
    CHECK(rtos_self() == &top);
    fake_tick(10);
    CHECK_EQ(top.wait_result, RTOS_OK);
    CHECK(m1.owner == &top);
}

int main(void)
{
    RUN(only_the_owner_may_unlock);
    RUN(owner_inherits_until_it_unlocks);
    RUN(without_inheritance_a_middle_task_takes_over);
    RUN(inheritance_follows_the_chain_of_owners);
    RUN(giving_up_takes_the_boost_back_down_the_chain);
    RUN(releasing_one_of_two_keeps_what_the_other_needs);
    RUN(release_order_does_not_matter);
    RUN(a_cycle_of_owners_is_refused);
    RUN(changing_priorities_keeps_inheritance_right);
    RUN(a_more_urgent_waiter_overtakes_in_the_queue);
    RUN(exiting_with_a_mutex_is_reported);
    RUN(a_timeout_after_the_unlock_changes_nothing);
    return CHECK_SUMMARY();
}
