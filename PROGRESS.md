# Progress

## Milestone 0: boot and test harness (done)
- Toolchain: arm-none-eabi-gcc 13.2.1, QEMU 8.2.2, machine `mps2-an385`.
- Boot, serial output, exit status through semihosting.
- `make test` runs PC tests (AddressSanitizer, UBSan) and QEMU tests.
- Checked: formatting output equals the C library's `snprintf` (23 checks); boot
  test passes in QEMU.

## Milestone 1: preemptive scheduler (done)
- 32 priorities, round-robin, delays, periodic delays, priority change, task
  exit, stack overflow check at each switch.
- Cortex-M3 context switch (PendSV), first task start (SVC), 1 kHz tick.
- Checked: 14 scheduler cases on the PC; in QEMU, two tasks verify r4-r11 while
  being time-sliced. With r8-r11 deliberately dropped from the switch, that
  test fails, so it does detect a broken switch.

## Milestone 2: semaphores and queues (done)
- Counting semaphores and fixed-size queues with timeouts, priority-ordered
  waiting, direct handoff, use from interrupt handlers.
- Checked: 11 cases on the PC; in QEMU, 2000 items through a 4-slot queue sum
  to 2000*2001/2, and a real interrupt wakes a higher-priority task before the
  next statement runs, but not inside a critical section.

## Milestone 3: mutex with priority inheritance (done)
- Inheritance along chains of owners, correct with several mutexes released in
  any order, withdrawn when a waiter times out; deadlock cycles are refused.
- Checked: 12 cases on the PC. Two planted bugs (no chain propagation, dropping
  straight to base priority on release) each made some fail. In QEMU, four tasks
  reach 309 of 1200 increments without the mutex and 1200 of 1200 with it.

## Milestone 4: shell and priority inversion demo (done, core complete)
- Interrupt-driven serial input, line editing, `help ps uptime demo trace exit`.
- Demo: semaphore and plain mutex leave H waiting 230 ticks, priority
  inheritance 30. Both figures were worked out by hand first:
  (40 - 10) + 200 = 230 and 40 - 10 = 30.
- Checked: a scripted serial session types at the shell and asserts them.

## Milestone 5: comparison against a reference model (done)
- `tools/model.py` implements the scheduling rules in Python; random task
  scripts run there and on the kernel in QEMU, and every step must match,
  including every task's priority.
- Checked: 20000 of 20000 scripts match (1.4 million log lines). Three planted
  bugs caused 37, 52 and 64 mismatches in 300 scripts.
- Found and fixed: 5 mismatches in a 5000-script run were a fault in the test
  runner (final state read after ticks had moved on), not in the kernel.

## Milestone 6: web timeline viewer (done)
- `docs/index.html` draws the demo from the kernel's own event trace; any new
  `trace` output can be pasted in.
- Checked in Chromium at 1280, 375 and 320 px, light and dark: it recomputes
  H's waits as 230, 230 and 30 from the raw events, no sideways scrolling, no
  clipped labels. Screenshots reviewed by eye; two phone layout faults fixed.

## Milestone 7: fault checks (done)
- MPU stack guard, read-only code memory, divide-by-zero trap, and a fault
  handler that names the task, the fault, the address and the registers.
- Three QEMU tests crash on purpose; all three failed before the change
  (hard fault or silence) and pass now. `make test`: 7/7 target tests.

## Milestone 8: review pass and fixes (done)
A separate review of the finished work found no critical defect. It did find
real problems, each now fixed, with a test where code changed:
- Two tasks of equal priority could starve each other when a more urgent task
  woke just before every tick. The slicing rule changed (decision 13).
- A finished task's memory could not safely be reused; added
  `rtos_task_release`.
- A kernel call from a too-urgent interrupt, or a task exiting inside a
  critical section, now stops with a message instead of corrupting or hanging.
- A panic could hang QEMU when the stack guard sat at the start of a 1 KB page.
- No test failed when a lock inside the kernel was removed. A stress test with
  a randomly timed interrupt now does (decision 16).
- The shell could swallow keys typed after Esc.
- The viewer accepted partial traces and crashed the tab on a huge tick value.
  Its test now compares the drawn bars with the events.
- Several statements in the documents were wrong or too strong.

The fixes themselves have not had a second review.

## Final checks, 2026-12-24
Run on a fresh clone:
- Build with warnings as errors: clean.
- PC tests under AddressSanitizer and UBSan: 0 failures.
- QEMU firmware tests: 10/10. Shell session: passed.
- Model comparison: 20000 of 20000 scripts match (1,427,178 log lines).
- Interrupt stress: 600 of 600 seeds pass.
- Viewer in Chromium at 1280, 375 and 320 px: passed.

Not checked: a physical board, real-time latency, the GitHub Actions workflow
(it runs only after a push), other browsers or a real phone, and the install
command on a fresh system.
