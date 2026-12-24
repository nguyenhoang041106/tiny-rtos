/* The pieces the shell and demo stand on: line editing, word splitting, the
 * task listing and the event trace. */
#include "check.h"
#include "fake_port.h"
#include "kernel.h"
#include "line.h"

#define STACK 64

static rtos_task_t a, h;
static uint32_t sa[STACK], sh[STACK];

static void body(void *arg)
{
    (void)arg;
}

/* Feeds text to the editor; returns the last completed line or NULL. */
static const char *type(line_t *l, const char *text)
{
    const char *done = NULL;
    for (; *text; text++) {
        const char *r = line_feed(l, *text);
        if (r)
            done = r;
    }
    return done;
}

static void line_editing(void)
{
    line_t l;
    line_init(&l);
    CHECK(strcmp(type(&l, "ps\r"), "ps") == 0);
    CHECK(type(&l, "\n") == NULL); /* the LF of a CR LF pair */
    CHECK(strcmp(type(&l, "helq\bp\n"), "help") == 0);
    CHECK(strcmp(type(&l, "helq\x7fp\n"), "help") == 0);
    CHECK(strcmp(type(&l, "\b\bx\n"), "x") == 0);
    CHECK(strcmp(type(&l, "oops\x15ps\n"), "ps") == 0); /* Ctrl-U */
    CHECK(strcmp(type(&l, "oops\x03ps\n"), "ps") == 0); /* Ctrl-C */
    CHECK(strcmp(type(&l, "p\x1b[As\n"), "ps") == 0);   /* arrow key */
    CHECK(strcmp(type(&l, "a\tb\x01" "c\n"), "a bc") == 0);
    CHECK(strcmp(type(&l, "\n"), "") == 0);
}

static void escape_keys_do_not_eat_typing(void)
{
    line_t l;
    line_init(&l);
    CHECK(strcmp(type(&l, "\x1b" "ps\n"), "ps") == 0);    /* Esc alone */
    CHECK(strcmp(type(&l, "p\x1b\x1b[As\n"), "ps") == 0); /* Esc, arrow */
    CHECK(strcmp(type(&l, "p\x1bOPs\n"), "ps") == 0);     /* F1 */
    CHECK(strcmp(type(&l, "p\x1b[15~s\n"), "ps") == 0);   /* F5 */

    /* A sequence cut off by Enter or Ctrl-U must not swallow that key. */
    const char *r = type(&l, "ps\x1b[\n");
    CHECK(r != NULL && strcmp(r, "ps") == 0);
    line_init(&l);
    r = type(&l, "ps\x1b\r");
    CHECK(r != NULL && strcmp(r, "ps") == 0);
    line_init(&l);
    r = type(&l, "zz\x1b[\x15ps\n");
    CHECK(r != NULL && strcmp(r, "ps") == 0);
}

static void a_long_line_is_cut_not_overrun(void)
{
    line_t l;
    line_init(&l);
    for (int i = 0; i < 500; i++)
        line_feed(&l, 'x');
    const char *r = line_feed(&l, '\n');
    CHECK_EQ(strlen(r), LINE_MAX_CHARS);
}

static void word_splitting(void)
{
    char text[] = "  demo   pi  extra ";
    char *argv[4];
    int n = line_split(text, argv, 4);
    CHECK_EQ(n, 3);
    CHECK(strcmp(argv[0], "demo") == 0);
    CHECK(strcmp(argv[1], "pi") == 0);
    CHECK(strcmp(argv[2], "extra") == 0);
    char many[] = "a b c d e f";
    CHECK_EQ(line_split(many, argv, 4), 4);
    char none[] = "   ";
    CHECK_EQ(line_split(none, argv, 4), 0);
}

static void the_task_listing_reports_each_task(void)
{
    fake_reset();
    rtos_task_create(&a, "alpha", body, NULL, 1, sa, STACK);
    rtos_task_create(&h, "high", body, NULL, 3, sh, STACK);
    rtos_start();
    a.stack[20] = 0; /* pretend the stack was used down to word 20 */
    rtos_delay(10);
    fake_tick(2);

    rtos_task_info_t info[8];
    CHECK_EQ(rtos_task_list(info, 8), 3);
    CHECK(strcmp(info[0].name, "alpha") == 0);
    CHECK_EQ(info[0].stack_unused, 20);
    CHECK_EQ(info[0].run_ticks, 2);
    CHECK_EQ(info[1].state, RTOS_TASK_SLEEPING);
    CHECK_EQ(info[1].base_priority, 3);
    CHECK(strcmp(info[2].name, "idle") == 0);
    CHECK_EQ(rtos_task_list(info, 1), 1);
}

static void the_trace_records_what_happened(void)
{
    static rtos_trace_event_t events[32];
    fake_reset();
    rtos_task_create(&a, "a", body, NULL, 1, sa, STACK);
    rtos_start();
    rtos_trace_start(events, 32);
    rtos_task_create(&h, "h", body, NULL, 3, sh, STACK);
    rtos_delay(2);
    fake_tick(2);
    rtos_trace_mark(9);
    size_t dropped = 99;
    size_t n = rtos_trace_stop(&dropped);

    static const struct {
        uint32_t tick;
        uint8_t type;
        const rtos_task_t *task;
        uint8_t value;
    } want[] = {
        { 0, RTOS_EV_READY, &h, 3 }, { 0, RTOS_EV_RUN, &h, 0 },
        { 0, RTOS_EV_SLEEP, &h, 0 }, { 0, RTOS_EV_RUN, &a, 0 },
        { 2, RTOS_EV_READY, &h, 3 }, { 2, RTOS_EV_RUN, &h, 0 },
        { 2, RTOS_EV_MARK, &h, 9 },
    };
    CHECK_EQ(dropped, 0);
    CHECK_EQ(n, sizeof want / sizeof want[0]);
    for (size_t i = 0; i < n && i < sizeof want / sizeof want[0]; i++) {
        CHECK_EQ(events[i].tick, want[i].tick);
        CHECK_EQ(events[i].type, want[i].type);
        CHECK_EQ(events[i].task, want[i].task->id);
        CHECK_EQ(events[i].value, want[i].value);
    }
    rtos_trace_mark(1); /* stopped: ignored */
    CHECK_EQ(events[n].type, 0);
}

static void a_full_trace_counts_what_it_drops(void)
{
    static rtos_trace_event_t events[2];
    fake_reset();
    rtos_task_create(&a, "a", body, NULL, 1, sa, STACK);
    rtos_start();
    rtos_trace_start(events, 2);
    for (int i = 0; i < 5; i++)
        rtos_trace_mark((uint8_t)i);
    size_t dropped;
    CHECK_EQ(rtos_trace_stop(&dropped), 2);
    CHECK_EQ(dropped, 3);
    CHECK_EQ(events[1].value, 1);
}

int main(void)
{
    RUN(line_editing);
    RUN(escape_keys_do_not_eat_typing);
    RUN(a_long_line_is_cut_not_overrun);
    RUN(word_splitting);
    RUN(the_task_listing_reports_each_task);
    RUN(the_trace_records_what_happened);
    RUN(a_full_trace_counts_what_it_drops);
    return CHECK_SUMMARY();
}
