#include <string.h>

#include "check.h"
#include "fake_port.h"
#include "kernel.h"

#define STACK 64

static rtos_task_t a, b, c, h;
static uint32_t sa[STACK], sb[STACK], sc[STACK], sh[STACK];

static void body(void *arg)
{
    (void)arg;
}

static void spawn(rtos_task_t *t, const char *name, unsigned prio,
                  uint32_t *stack)
{
    CHECK_EQ(rtos_task_create(t, name, body, NULL, prio, stack, STACK),
             RTOS_OK);
}

static void highest_priority_runs_first(void)
{
    fake_reset();
    spawn(&a, "a", 1, sa);
    spawn(&b, "b", 3, sb);
    spawn(&c, "c", 2, sc);
    rtos_start();
    CHECK(rtos_self() == &b);
}

static void new_higher_task_preempts_at_once(void)
{
    fake_reset();
    spawn(&a, "a", 1, sa);
    rtos_start();
    CHECK(rtos_self() == &a);
    spawn(&h, "h", 5, sh);
    CHECK(rtos_self() == &h);
}

static void delay_wakes_on_the_exact_tick(void)
{
    fake_reset();
    spawn(&a, "a", 1, sa);
    spawn(&h, "h", 5, sh);
    rtos_start();
    CHECK_EQ(rtos_delay(3), RTOS_OK);
    CHECK(rtos_self() == &a);
    fake_tick(2);
    CHECK(rtos_self() == &a);
    fake_tick(1);
    CHECK(rtos_self() == &h);
    CHECK_EQ(rtos_now(), 3);
}

static void equal_priorities_take_turns(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 2, sb);
    spawn(&c, "c", 2, sc);
    rtos_start();
    rtos_task_t *expect[] = { &a, &b, &c, &a, &b, &c };
    for (int i = 0; i < 6; i++) {
        CHECK(rtos_self() == expect[i]);
        fake_tick(1);
    }
    CHECK_EQ(a.run_ticks, 2);
    CHECK_EQ(c.run_ticks, 2);
}

static void preempted_task_keeps_its_turn(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 2, sb);
    rtos_start();
    spawn(&h, "h", 5, sh); /* preempts a between ticks */
    rtos_delay(100);
    CHECK(rtos_self() == &a);
}

/* A task released just before every tick is the one each tick interrupts. The
 * two tasks below it must still take turns. */
static void neighbours_of_a_task_timed_to_the_tick_still_take_turns(void)
{
    static rtos_sem_t release;
    fake_reset();
    rtos_sem_init(&release, 0, 1);
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 2, sb);
    spawn(&h, "h", 3, sh);
    rtos_start();
    rtos_sem_wait(&release, RTOS_WAIT_FOREVER); /* h waits; a runs */
    rtos_task_t *expect[] = { &b, &a, &b, &a };
    for (int i = 0; i < 4; i++) {
        fake_isr_begin();
        rtos_sem_post(&release);
        fake_isr_end(); /* h preempts */
        fake_tick(1);   /* the tick lands while h runs */
        rtos_sem_wait(&release, RTOS_WAIT_FOREVER);
        CHECK(rtos_self() == expect[i]);
    }
}

static void yield_from_an_interrupt_does_nothing(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 2, sb);
    rtos_start();
    fake_isr_begin();
    rtos_yield();
    fake_isr_end();
    CHECK(rtos_self() == &a);
}

static void a_finished_task_can_be_released(void)
{
    rtos_task_info_t info[4];
    fake_reset();
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 1, sb);
    rtos_start();
    CHECK_EQ(rtos_task_release(&a), RTOS_ERR_PARAM); /* running */
    CHECK_EQ(rtos_task_release(&b), RTOS_ERR_PARAM); /* ready */
    rtos_task_exit();
    CHECK_EQ(rtos_task_release(&a), RTOS_OK);
    CHECK_EQ(rtos_task_release(&a), RTOS_ERR_PARAM); /* already gone */
    memset(&a, 0xEE, sizeof a); /* the memory is the caller's again */
    memset(sa, 0xEE, sizeof sa);
    CHECK_EQ(rtos_task_list(info, 4), 2);
    CHECK(strcmp(info[0].name, "b") == 0);
    spawn(&a, "a", 2, sa);
    CHECK_EQ(rtos_task_list(info, 4), 3);
    CHECK(rtos_self() == &a);
}

/* Between rtos_task_exit and the switch the task still owns the CPU, its stack
 * and the guard. An interrupt served there must not reuse them. */
static void an_exiting_task_cannot_be_reused_before_the_switch(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 1, sb);
    rtos_start();
    fake_hold_switches(true);
    rtos_task_exit();
    CHECK(rtos_self() == &a);
    fake_isr_begin();
    CHECK_EQ(rtos_task_create(&a, "a", body, NULL, 2, sa, STACK),
             RTOS_ERR_PARAM);
    CHECK_EQ(rtos_task_release(&a), RTOS_ERR_PARAM);
    fake_isr_end();
    fake_hold_switches(false);
    CHECK(rtos_self() == &b);
    spawn(&a, "a", 2, sa);
    CHECK(rtos_self() == &a);
}

static void exit_where_it_cannot_work_is_reported(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    rtos_start();
    uint32_t key = rtos_critical_enter();
    rtos_task_exit();
    rtos_critical_exit(key);
    CHECK_EQ(fake_panics, 1);
    CHECK(strcmp(fake_panic_message,
                 "task exited inside a critical section") == 0);
    fake_isr_begin();
    rtos_task_exit();
    fake_isr_end();
    CHECK_EQ(fake_panics, 2);
    CHECK(strcmp(fake_panic_message,
                 "rtos_task_exit called outside a task") == 0);
    CHECK_EQ(a.state, RTOS_TASK_READY);
}

static void a_stack_pointer_below_the_stack_is_reported(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    rtos_start();
    a.sp = a.stack - 1;
    rtos_delay(1);
    CHECK_EQ(fake_panics, 1);
}

static void yield_goes_to_the_back(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 2, sb);
    rtos_start();
    rtos_yield();
    CHECK(rtos_self() == &b);
    rtos_yield();
    CHECK(rtos_self() == &a);
}

static void same_tick_wakes_in_the_order_they_slept(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 2, sb);
    spawn(&c, "c", 2, sc);
    rtos_start();
    CHECK(rtos_self() == &a);
    rtos_delay(5);
    CHECK(rtos_self() == &b);
    rtos_delay(5);
    CHECK(rtos_self() == &c);
    rtos_delay(5);
    fake_tick(5);
    CHECK(rtos_self() == &a);
}

static void sleepers_on_both_sides_of_the_wrap_wake_in_order(void)
{
    fake_reset();
    kernel_set_ticks(0xFFFFFFFCu);
    spawn(&a, "a", 3, sa);
    spawn(&b, "b", 2, sb);
    spawn(&c, "c", 1, sc);
    rtos_start();
    rtos_delay(10); /* a: ends after the wrap, at 6 */
    rtos_delay(2);  /* b: ends before it, at 0xFFFFFFFE */
    CHECK(rtos_self() == &c);
    fake_tick(2);
    CHECK(rtos_self() == &b);
    CHECK_EQ(a.state, RTOS_TASK_SLEEPING);
    fake_tick(8);
    CHECK(rtos_self() == &a);
}

static void delay_until_keeps_its_period_across_the_wrap(void)
{
    fake_reset();
    kernel_set_ticks(0xFFFFFFFCu);
    spawn(&a, "a", 2, sa);
    rtos_start();
    rtos_tick_t last = 0xFFFFFFFCu;
    CHECK_EQ(rtos_delay_until(&last, 8), RTOS_OK); /* until tick 4 */
    CHECK_EQ(last, 4);
    CHECK_EQ(a.state, RTOS_TASK_SLEEPING);
    fake_tick(7);
    CHECK_EQ(a.state, RTOS_TASK_SLEEPING);
    fake_tick(1);
    CHECK(rtos_self() == &a);
}

static void idle_runs_when_nothing_else_can(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    rtos_start();
    rtos_delay(1);
    CHECK_EQ(rtos_self()->priority, 0);
    fake_tick(1);
    CHECK(rtos_self() == &a);
}

static void delay_survives_tick_counter_wrap(void)
{
    fake_reset();
    kernel_set_ticks(0xFFFFFFFEu);
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 1, sb);
    rtos_start();
    rtos_delay(4); /* ends at tick 2 */
    CHECK(rtos_self() == &b);
    fake_tick(3);
    CHECK(rtos_self() == &b);
    fake_tick(1);
    CHECK(rtos_self() == &a);
    CHECK_EQ(rtos_now(), 2);
}

static void delay_until_keeps_a_fixed_period(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    rtos_start();
    rtos_tick_t last = rtos_now();
    fake_tick(3); /* three ticks of work */
    CHECK_EQ(rtos_delay_until(&last, 10), RTOS_OK);
    CHECK_EQ(last, 10);
    fake_tick(7);
    CHECK(rtos_self() == &a);
    CHECK_EQ(rtos_now(), 10);
    fake_tick(12); /* overran: the next release time has passed */
    CHECK_EQ(rtos_delay_until(&last, 10), RTOS_TIMEOUT);
    CHECK_EQ(last, 20);
    CHECK(rtos_self() == &a);
}

static void lowered_running_task_goes_to_front_of_new_level(void)
{
    fake_reset();
    spawn(&a, "a", 1, sa);
    spawn(&h, "h", 5, sh);
    rtos_start();
    CHECK_EQ(rtos_task_set_priority(&h, 1), RTOS_OK);
    CHECK(rtos_self() == &h);
    CHECK_EQ(rtos_task_set_priority(&a, 3), RTOS_OK);
    CHECK(rtos_self() == &a);
}

static void a_task_that_returns_is_gone(void)
{
    fake_reset();
    spawn(&a, "a", 1, sa);
    spawn(&h, "h", 5, sh);
    rtos_start();
    rtos_task_exit();
    CHECK(rtos_self() == &a);
    fake_tick(10);
    CHECK(rtos_self() == &a);
    CHECK_EQ(h.state, RTOS_TASK_DONE);
}

static void bad_arguments_and_contexts_are_refused(void)
{
    fake_reset();
    CHECK_EQ(rtos_task_create(&a, "a", body, NULL, 32, sa, STACK),
             RTOS_ERR_PARAM);
    CHECK_EQ(rtos_task_create(&a, "a", body, NULL, 0, sa, STACK),
             RTOS_ERR_PARAM);
    CHECK_EQ(rtos_task_create(&a, "a", body, NULL, 1, sa, 8), RTOS_ERR_PARAM);
    CHECK_EQ(rtos_delay(1), RTOS_ERR_CONTEXT); /* not started */
    spawn(&a, "a", 1, sa);
    CHECK_EQ(rtos_task_create(&a, "again", body, NULL, 1, sa, STACK),
             RTOS_ERR_PARAM);
    rtos_start();
    fake_isr_begin();
    CHECK_EQ(rtos_delay(1), RTOS_ERR_CONTEXT);
    fake_isr_end();
    uint32_t key = rtos_critical_enter();
    CHECK_EQ(rtos_delay(1), RTOS_ERR_CONTEXT);
    rtos_critical_exit(key);
    CHECK_EQ(rtos_delay(0x80000000u), RTOS_ERR_PARAM);
}

static void overflowed_stack_is_reported(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 1, sb);
    rtos_start();
    a.stack[0] = 0; /* something wrote past the bottom of a's stack */
    rtos_delay(5);
    CHECK_EQ(fake_panics, 1);
    CHECK(strcmp(fake_panic_message, "stack overflow in task a") == 0);
}

static void each_switch_moves_the_stack_guard(void)
{
    fake_reset();
    spawn(&a, "a", 2, sa);
    spawn(&b, "b", 1, sb);
    rtos_start();
    CHECK(fake_guard >= sa && fake_guard < sa + STACK);
    CHECK_EQ((uintptr_t)fake_guard % 32, 0);
    CHECK(a.stack == fake_guard + 8); /* the usable part starts above it */
    CHECK_EQ(a.stack + a.stack_words - sa, STACK);
    rtos_delay(5);
    CHECK(fake_guard >= sb && fake_guard < sb + STACK);
}

int main(void)
{
    RUN(neighbours_of_a_task_timed_to_the_tick_still_take_turns);
    RUN(yield_from_an_interrupt_does_nothing);
    RUN(a_finished_task_can_be_released);
    RUN(an_exiting_task_cannot_be_reused_before_the_switch);
    RUN(exit_where_it_cannot_work_is_reported);
    RUN(a_stack_pointer_below_the_stack_is_reported);
    RUN(sleepers_on_both_sides_of_the_wrap_wake_in_order);
    RUN(delay_until_keeps_its_period_across_the_wrap);
    RUN(each_switch_moves_the_stack_guard);
    RUN(highest_priority_runs_first);
    RUN(new_higher_task_preempts_at_once);
    RUN(delay_wakes_on_the_exact_tick);
    RUN(equal_priorities_take_turns);
    RUN(preempted_task_keeps_its_turn);
    RUN(yield_goes_to_the_back);
    RUN(same_tick_wakes_in_the_order_they_slept);
    RUN(idle_runs_when_nothing_else_can);
    RUN(delay_survives_tick_counter_wrap);
    RUN(delay_until_keeps_a_fixed_period);
    RUN(lowered_running_task_goes_to_front_of_new_level);
    RUN(a_task_that_returns_is_gone);
    RUN(bad_arguments_and_contexts_are_refused);
    RUN(overflowed_stack_is_reported);
    return CHECK_SUMMARY();
}
