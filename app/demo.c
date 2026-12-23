/* Priority inversion, and the fix.
 *
 *   L (low)    takes a shared resource and needs 40 ticks of CPU with it.
 *   H (high)   asks for the same resource at tick 10.
 *   M (middle) wakes at tick 15 and computes for 200 ticks. It never touches
 *              the resource.
 *
 * With a semaphore or a mutex without inheritance, M preempts L, so H ends up
 * waiting for M, a task less urgent than itself. With priority inheritance L
 * runs at H's priority while H waits, and M has to wait its turn.
 *
 * The same three tasks run all three variants; only the lock differs. */
#include "demo.h"

#include <string.h>

#include "console.h"
#include "rtos.h"

#define CS_TICKS      40u  /* L's time with the resource */
#define H_ARRIVES     10u
#define M_ARRIVES     15u
#define M_TICKS       200u
#define H_DEADLINE    100u /* longest acceptable wait */
#define COLUMN_TICKS  5u
#define COLUMNS       60u
#define TRACE_EVENTS  128u
#define STACK_WORDS   256u

enum { MARK_WANT = 1, MARK_GOT, MARK_RELEASE };
enum { TASK_H, TASK_M, TASK_L, TASKS };
enum { VAR_SEM, VAR_PLAIN, VAR_PI, VARIANTS };

static const char *const variant_key[VARIANTS] = { "sem", "plain", "pi" };
static const char *const variant_title[VARIANTS] = {
    "semaphore used as a lock", "mutex without inheritance",
    "mutex with priority inheritance",
};
static const char *const task_name[TASKS] = { "H", "M", "L" };

struct run {
    rtos_trace_event_t events[TRACE_EVENTS];
    size_t count, dropped;
    rtos_tick_t start;
    uint8_t id[TASKS];
    bool present;
};

static struct run runs[VARIANTS];
static rtos_task_t tasks[TASKS];
static uint32_t stacks[TASKS][STACK_WORDS];
static rtos_sem_t sem_lock, finished;
static rtos_mutex_t mutex_lock;
static int variant;
static rtos_tick_t start, waited;

/* Uses the CPU for this many ticks of its own running time, however often the
 * caller is preempted on the way. */
static void burn(uint32_t ticks)
{
    const volatile uint32_t *ran = &rtos_self()->run_ticks;
    uint32_t from = *ran;
    while (*ran - from < ticks) {
    }
}

static void acquire(void)
{
    rtos_trace_mark(MARK_WANT);
    if (variant == VAR_SEM)
        rtos_sem_wait(&sem_lock, RTOS_WAIT_FOREVER);
    else
        rtos_mutex_lock(&mutex_lock, RTOS_WAIT_FOREVER);
    rtos_trace_mark(MARK_GOT);
}

static void release(void)
{
    rtos_trace_mark(MARK_RELEASE);
    if (variant == VAR_SEM)
        rtos_sem_post(&sem_lock);
    else
        rtos_mutex_unlock(&mutex_lock);
}

static void low_task(void *arg)
{
    (void)arg;
    acquire();
    burn(CS_TICKS);
    release();
    burn(5);
    rtos_sem_post(&finished);
}

static void high_task(void *arg)
{
    (void)arg;
    rtos_tick_t at = start;
    rtos_delay_until(&at, H_ARRIVES);
    rtos_tick_t asked = rtos_now();
    acquire();
    waited = rtos_now() - asked;
    burn(5);
    release();
    rtos_sem_post(&finished);
}

static void middle_task(void *arg)
{
    (void)arg;
    rtos_tick_t at = start;
    rtos_delay_until(&at, M_ARRIVES);
    burn(M_TICKS);
    rtos_sem_post(&finished);
}

/* ---- drawing --------------------------------------------------------- */

struct view {
    uint8_t state, priority;
    bool wants, holds;
};
enum { ST_NONE, ST_READY, ST_ASLEEP, ST_BLOCKED, ST_DONE };

static void apply(struct view *v, const rtos_trace_event_t *e)
{
    switch (e->type) {
    case RTOS_EV_READY: v->state = ST_READY; v->priority = e->value; break;
    case RTOS_EV_SLEEP: v->state = ST_ASLEEP; break;
    case RTOS_EV_BLOCK: v->state = ST_BLOCKED; break;
    case RTOS_EV_EXIT: v->state = ST_DONE; break;
    case RTOS_EV_PRIO: v->priority = e->value; break;
    case RTOS_EV_MARK:
        v->wants = e->value == MARK_WANT;
        v->holds = e->value == MARK_GOT;
        break;
    default: break;
    }
}

static char cell(const struct view *v, bool running)
{
    if (running)
        return v->holds ? 'R' : '#';
    if (v->state == ST_BLOCKED && v->wants)
        return 'w';
    return v->state == ST_READY ? '.' : ' ';
}

/* Each column shows the state during the tick it starts on. */
static void draw(const struct run *r)
{
    char rows[TASKS][COLUMNS + 1], low_priority[COLUMNS + 1];
    struct view view[TASKS];
    memset(view, 0, sizeof view);
    int running = -1;
    size_t next = 0, columns = 0;
    uint32_t end = r->count ? r->events[r->count - 1].tick - r->start : 0;

    while (columns < COLUMNS && columns * COLUMN_TICKS < end) {
        while (next < r->count &&
               r->events[next].tick - r->start <= columns * COLUMN_TICKS) {
            const rtos_trace_event_t *e = &r->events[next++];
            if (e->type == RTOS_EV_RUN)
                running = -1;
            for (int t = 0; t < TASKS; t++) {
                if (e->task != r->id[t])
                    continue;
                if (e->type == RTOS_EV_RUN)
                    running = t;
                apply(&view[t], e);
            }
        }
        for (int t = 0; t < TASKS; t++)
            rows[t][columns] = cell(&view[t], running == t);
        low_priority[columns] =
            view[TASK_L].state == ST_DONE
                ? ' '
                : (char)('0' + view[TASK_L].priority);
        columns++;
    }

    console_printf("  tick   0");
    for (uint32_t t = 50; t < columns * COLUMN_TICKS; t += 50)
        console_printf("%10lu", (unsigned long)t);
    console_printf("\n");
    for (int t = 0; t < TASKS; t++) {
        rows[t][columns] = '\0';
        console_printf("  %-6s %s\n", task_name[t], rows[t]);
    }
    low_priority[columns] = '\0';
    console_printf("  L prio %s\n", low_priority);
}

/* ---- running --------------------------------------------------------- */

static void run_variant(int which)
{
    static void (*const entry[TASKS])(void *) = { high_task, middle_task,
                                                  low_task };
    static const unsigned priority[TASKS] = { DEMO_PRIO_H, DEMO_PRIO_M,
                                              DEMO_PRIO_L };
    struct run *r = &runs[which];
    variant = which;
    rtos_sem_init(&sem_lock, 1, 1);
    rtos_sem_init(&finished, 0, TASKS);
    rtos_mutex_init(&mutex_lock, which == VAR_PI ? RTOS_MUTEX_INHERIT
                                                 : RTOS_MUTEX_NO_INHERIT);

    rtos_delay(1); /* start just after a tick, so the times come out exact */
    start = rtos_now();
    rtos_trace_start(r->events, TRACE_EVENTS);
    for (int t = 0; t < TASKS; t++) {
        /* The caller is more urgent, so none runs until it waits below. */
        rtos_task_create(&tasks[t], task_name[t], entry[t], NULL, priority[t],
                         stacks[t], STACK_WORDS);
        r->id[t] = tasks[t].id;
    }
    for (int t = 0; t < TASKS; t++)
        rtos_sem_wait(&finished, RTOS_WAIT_FOREVER);
    rtos_delay(1); /* let the last one return before its memory is reused */

    r->count = rtos_trace_stop(&r->dropped);
    r->start = start;
    r->present = true;

    console_printf("\n[%s]\n", variant_title[which]);
    console_printf("  H waited %lu ticks: deadline %s\n",
                   (unsigned long)waited,
                   waited <= H_DEADLINE ? "met" : "MISSED");
    draw(r);
}

int demo_run(const char *which)
{
    bool all = strcmp(which, "all") == 0;
    int only = -1;
    for (int v = 0; v < VARIANTS; v++)
        if (strcmp(which, variant_key[v]) == 0)
            only = v;
    if (!all && only < 0)
        return 0;

    console_printf("Priority inversion. L holds a resource for %u ticks of "
                   "work.\n", CS_TICKS);
    console_printf("H wants it at tick %u and can wait %u ticks. M runs %u "
                   "ticks from %u.\n",
                   H_ARRIVES, H_DEADLINE, M_TICKS, M_ARRIVES);
    for (int v = 0; v < VARIANTS; v++) {
        runs[v].present = false;
        if (all || v == only)
            run_variant(v);
    }
    console_printf("\n  R running with the resource   # running\n"
                   "  w waiting for the resource    . ready, not running\n");
    return 1;
}

void demo_dump_trace(void)
{
    static const char *const kind[] = { "?", "run", "ready", "sleep", "block",
                                        "prio", "exit", "mark" };
    bool any = false;
    for (int v = 0; v < VARIANTS; v++) {
        const struct run *r = &runs[v];
        if (!r->present)
            continue;
        any = true;
        console_printf("TRACE BEGIN %s\n", variant_key[v]);
        for (int t = 0; t < TASKS; t++)
            console_printf("T %u %s\n", r->id[t], task_name[t]);
        for (size_t i = 0; i < r->count; i++) {
            const rtos_trace_event_t *e = &r->events[i];
            console_printf("E %lu %s %u %u\n",
                           (unsigned long)(e->tick - r->start), kind[e->type],
                           e->task, e->value);
        }
        console_printf("TRACE END dropped=%lu\n", (unsigned long)r->dropped);
    }
    if (!any)
        console_printf("no trace yet: run demo first\n");
}
