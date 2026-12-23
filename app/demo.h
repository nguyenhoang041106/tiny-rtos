/* The priority inversion demonstration. Must be run from a task more urgent
 * than DEMO_PRIO_H. */
#ifndef DEMO_H
#define DEMO_H

#define DEMO_PRIO_L 1u
#define DEMO_PRIO_M 2u
#define DEMO_PRIO_H 3u

/* which: "sem", "plain", "pi" or "all". Returns 0 for anything else. */
int demo_run(const char *which);
/* Prints the traces of the last run for tools/trace_viewer.html. */
void demo_dump_trace(void);

#endif
