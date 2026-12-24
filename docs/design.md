# tiny-rtos design

Date: 2026-12-24. The reasons behind each choice are in `docs/decisions.md`.

## Intent

A small preemptive real-time operating system for ARM Cortex-M, written from
scratch in C, that runs in QEMU. It is a portfolio and interview project, so it
has to be small enough to explain line by line, and every claim it makes has to
be checked against something other than itself.

## Goals

1. Preemptive, fixed-priority scheduler with round-robin among equal priorities.
2. Counting semaphores, message queues, mutexes with priority inheritance,
   all with timeouts.
3. A shell over the serial port.
4. A demo that shows priority inversion and its fix, with numbers that can be
   worked out by hand.

Not goals: dynamic memory, multiple cores, user/kernel separation, real
hardware support, POSIX compatibility.

## Target

QEMU `mps2-an385` (Cortex-M3, 25 MHz, CMSDK UART). Semihosting is used only to
exit QEMU with a status code, so tests can report pass or fail.

## Structure

| Path | Contents | Knows about hardware |
|------|----------|----------------------|
| `include/rtos.h` | public API and object types | no |
| `kernel/` | scheduler, semaphore, mutex, queue, trace | no |
| `port/cortex_m3/` | context switch, critical sections, tick | CPU only |
| `bsp/mps2/` | startup, linker script, UART, exit | board |
| `lib/` | small formatted output | no |
| `app/` | shell and demos | no |
| `tests/host/` | kernel logic compiled natively with a fake port | no |
| `tests/target/` | firmware tests run in QEMU | yes |
| `tools/` | test runners, reference model, trace viewer | no |

The kernel reaches the CPU only through `port.h` (enter/exit critical section,
request a context switch, initialise a stack, start the first task, set the
stack guard, stop with a message). That seam lets the whole kernel be unit tested on the PC under
AddressSanitizer.

## Scheduling rules

These rules are the contract that the tests and the Python reference model are
written from.

- Priorities 0 to 31. A larger number is more urgent. 0 is the idle task.
- The running task is always the first task of the highest non-empty ready list.
- A task that becomes ready joins the back of its priority's list.
- A task preempted by a higher priority keeps its place at the front, until the
  next tick.
- On each tick, in this order: the tick is charged to the running task; tasks
  whose timeout ends are made ready, in the order their waits end and then the
  order they started waiting; then, in every priority list, if the task of that
  priority that most recently had the CPU had it since the previous tick and is
  still first, it moves to the back.
- Yield moves the running task to the back of its list.
- Waiters on a semaphore, mutex or queue are served highest priority first,
  first come first served within a priority.
- A released mutex or posted semaphore is handed straight to the first waiter.
- The lowest 32-byte block of each stack is a guard with no access, and code
  memory is read-only, so the usual memory mistakes fault at once.
- A task's effective priority is the maximum of its base priority and the
  priorities of the first waiters on the inheriting mutexes it owns. This
  follows chains of owners, and is recalculated when a waiter gives up.
- A task whose priority changes joins the back of its new ready list or wait
  queue, except the running task when its priority drops: it goes to the front.

## Testing

1. Host unit tests for every kernel rule above.
2. Target tests in QEMU for what only the real CPU can show: register
   preservation across switches, stack alignment, interrupt use, timing.
3. A Python reference model written from the rules above. Random task scripts
   run both there and in QEMU, and the event logs must match exactly.
4. A stress run: tasks and a randomly timed interrupt use the kernel together,
   and its invariants are checked every tick.
5. The demo's blocking times compared with hand arithmetic.

## Approaches considered

- **Cooperative first, preemption later.** Easier start, but the API and locking
  would be reshaped halfway. Rejected.
- **Preemptive kernel with a hardware seam (chosen).** Slightly more structure,
  and the kernel logic becomes testable on the PC.
- **Clone of FreeRTOS internals.** Proven design, but less to explain as one's
  own, and it brings features this project does not need.
