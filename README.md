# tiny-rtos

A small preemptive real-time operating system for ARM Cortex-M3, written from
scratch in C and run in QEMU. About 1,300 lines of kernel and port code, no
dynamic memory. It uses nothing from outside but the compiler and a few C
library functions such as `memcpy`.

- Fixed-priority preemptive scheduler, round-robin among equal priorities
- Counting semaphores, message queues, mutexes, all with timeouts
- Priority inheritance through chains of mutexes, and deadlock refusal
- MPU stack guard and fault reports that name the task
- A shell on the serial port, and a demo of priority inversion and its fix

![The three demo runs drawn from the kernel's trace](docs/screenshots/viewer-desktop.png)

## Build and run

On Ubuntu or Debian:

```sh
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi qemu-system-arm \
                 make gcc python3
make
make run      # then type: help, demo, ps, trace, exit
```

## The demo

Task L (low priority) holds a resource and needs 40 ticks of work with it. H
(high) asks for it at tick 10 and can wait 100 ticks. M (middle) wakes at tick
15, computes for 200 ticks and never touches the resource.

```
[mutex without inheritance]
  H waited 230 ticks: deadline MISSED
  tick   0        50       100       150       200       250
  H        wwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwwR
  M         ########################################
  L      RRR........................................RRRRR.#
  L prio 11111111111111111111111111111111111111111111111111

[mutex with priority inheritance]
  H waited 30 ticks: deadline met
  tick   0        50       100       150       200       250
  H        wwwwwwR
  M         ......########################################
  L      RRRRRRRR.........................................#
  L prio 11333333111111111111111111111111111111111111111111

  R running with the resource   # running
  w waiting for the resource    . ready, not running
```

The waits can be checked by hand. Without inheritance, L has done 10 of its 40
ticks when H blocks and 15 when M takes the CPU. M runs 200 ticks, then L does
the remaining 25, so H gets the resource at 15 + 200 + 25 = 240, having waited
230. With inheritance L runs straight through to tick 40, so H waits 30.

The same runs as timelines:
<https://nguyenhoang041106.github.io/tiny-rtos/> (or open `docs/index.html`
from a clone). Paste the output of the shell's `trace` command into the page to
draw a new run.

## Tests

```sh
make test          # everything below except the viewer
make test-host     # kernel logic compiled natively, under ASan and UBSan
make test-target   # firmware tests in QEMU, including deliberate crashes
make test-shell    # drives the shell over the serial port
make test-diff     # random task scripts, QEMU against a Python model
make test-diff SEEDS=20000
make test-stress   # six busy tasks, interrupted by a timer at random moments
make test-viewer   # needs: pip install playwright && playwright install chromium
```

`test-diff` compares two things that share no code: the kernel running in QEMU
and `tools/model.py`, a model written from the scheduling rules in
`docs/design.md`. Their event logs must match line for line.

`test-stress` checks, at every tick, that priorities and wait states still agree
with each other. It is the test that fails if a lock inside the kernel is
removed.

## Layout

| Path | Contents |
|------|----------|
| `include/rtos.h` | public API |
| `kernel/` | scheduler, semaphore, mutex, queue, trace; no hardware access |
| `port/cortex_m3/` | context switch, critical sections, tick, MPU, faults |
| `bsp/mps2/` | startup, linker script, UART, exit |
| `app/` | shell and demo |
| `tests/`, `tools/` | tests, test runners, reference model |
| `docs/` | how it works, design, decisions, trace viewer |

Start with [docs/how-it-works.md](docs/how-it-works.md).

## Limits

- Runs in QEMU only; it has not been tried on a physical board. QEMU does not
  model instruction timing, so nothing here measures real-time latency.
- One core, one address space. All tasks are privileged: the MPU catches
  mistakes, not hostile code.
- `ps` CPU figures are sampled once per tick, so a task that always runs
  between ticks shows as zero.
- Kernel operations mask interrupts while they walk lists or copy queue items,
  so worst-case masking time grows with the number of tasks and the item size.
  Creating a task and listing tasks also walk a whole stack with interrupts
  masked, so their time grows with the stack size.
- The interrupt stack has no guard.
- A large local array can jump over a stack guard, and the check at each switch
  may miss that too.
- The viewer rejects cut-off and garbled traces, but cannot tell when whole
  lines are missing from the middle of a paste.
- No task deletion from outside, no software timers, no event flags.
