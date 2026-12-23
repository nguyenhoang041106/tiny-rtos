/* The command shell on the serial port. */
#include "shell.h"

#include <string.h>

#include "board.h"
#include "console.h"
#include "demo.h"
#include "line.h"
#include "rtos.h"

#define MAX_WORDS  4
#define MAX_TASKS  16

_Static_assert(SHELL_PRIORITY > DEMO_PRIO_H, "the shell runs the demo");

struct command {
    const char *name, *help;
    void (*run)(int argc, char **argv);
};

static const struct command commands[];

static void cmd_help(int argc, char **argv);

static void cmd_ps(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    static rtos_task_info_t info[MAX_TASKS];
    static const char *const state[] = { "-", "ready", "sleep", "block",
                                         "done" };
    size_t n = rtos_task_list(info, MAX_TASKS);
    uint32_t total = rtos_now();

    console_printf("name     state  prio base    ticks  cpu%%  switches  "
                   "stack free\n");
    for (size_t i = 0; i < n; i++) {
        const rtos_task_info_t *t = &info[i];
        bool self = t->id == rtos_self()->id;
        unsigned percent =
            total ? (unsigned)((uint64_t)t->run_ticks * 100u / total) : 0;
        console_printf("%-8s %-5s  %4u %4u %8lu  %4u  %8lu  %4lu/%lu\n",
                       t->name, self ? "run" : state[t->state], t->priority,
                       t->base_priority, (unsigned long)t->run_ticks, percent,
                       (unsigned long)t->switches,
                       (unsigned long)t->stack_unused,
                       (unsigned long)t->stack_words);
    }
}

static void cmd_uptime(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    rtos_tick_t now = rtos_now();
    console_printf("%lu ticks (%lu.%03lu s)\n", (unsigned long)now,
                   (unsigned long)(now / RTOS_TICK_HZ),
                   (unsigned long)(now % RTOS_TICK_HZ));
}

static void cmd_demo(int argc, char **argv)
{
    if (!demo_run(argc > 1 ? argv[1] : "all"))
        console_printf("usage: demo [all|sem|plain|pi]\n");
}

static void cmd_trace(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    demo_dump_trace();
}

static void cmd_exit(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    console_printf("bye\n");
    board_exit(0);
}

static const struct command commands[] = {
    { "help", "this list", cmd_help },
    { "ps", "tasks, priorities and stack use", cmd_ps },
    { "uptime", "time since start", cmd_uptime },
    { "demo", "priority inversion and its fix [all|sem|plain|pi]", cmd_demo },
    { "trace", "events of the last demo, for the trace viewer", cmd_trace },
    { "exit", "stop QEMU", cmd_exit },
};

#define COMMANDS (sizeof commands / sizeof commands[0])

static void cmd_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    for (size_t i = 0; i < COMMANDS; i++)
        console_printf("  %-8s %s\n", commands[i].name, commands[i].help);
}

static void execute(char *text)
{
    char *argv[MAX_WORDS];
    int argc = line_split(text, argv, MAX_WORDS);
    if (argc == 0)
        return;
    for (size_t i = 0; i < COMMANDS; i++) {
        if (strcmp(argv[0], commands[i].name) == 0) {
            commands[i].run(argc, argv);
            return;
        }
    }
    console_printf("unknown command: %s (try help)\n", argv[0]);
}

static void shell_task(void *arg)
{
    (void)arg;
    static line_t line;
    line_init(&line);
    console_printf("\ntiny-rtos shell. Type help.\nrtos> ");
    for (;;) {
        char c = console_getc();
        size_t before = line.length;
        char *text = line_feed(&line, c);
        if (text) {
            console_printf("\n");
            execute(text);
            console_printf("rtos> ");
        } else if (line.length > before) {
            console_printf("%c", c == '\t' ? ' ' : c);
        } else {
            while (before-- > line.length)
                console_printf("\b \b");
        }
    }
}

void shell_start(void)
{
    static rtos_task_t task;
    static uint32_t stack[512];
    rtos_task_create(&task, "shell", shell_task, NULL, SHELL_PRIORITY, stack,
                     512);
}
