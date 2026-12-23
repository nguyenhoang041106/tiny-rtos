# tiny-rtos implementation plan

> Built milestone by milestone, with tests written first and one independent
> review at the end.

**Spec:** `docs/design.md`

**Global constraints:** C11, `arm-none-eabi-gcc`, QEMU `mps2-an385`, no dynamic
memory, no paid services, warnings are errors.

| # | Milestone | Proof that it works |
|---|-----------|---------------------|
| 0 | Boot, serial output, test harness | boot test exits QEMU with status 0 |
| 1 | Scheduler, context switch, delays | host scheduler tests; target preemption and register tests |
| 2 | Semaphores, queues | host tests; target producer/consumer and ISR post |
| 3 | Mutex with priority inheritance | host tests for chains, timeouts, deadlock; target test |
| 4 | Shell, inversion demo | scripted serial session; blocking times equal hand arithmetic |
| 5 | Reference model comparison | random scripts give identical logs |
| 6 | Trace viewer | checked in a real browser at desktop and phone widths |
| 7 | Fault reports and stack guard | deliberate overflow is caught and named |
| 8 | Docs, independent review | fixes have regression tests |

## Review focus

1. A timeout and a release landing on the same tick.
2. Priority inheritance when a task owns several mutexes and releases them out
   of order.
3. Kernel calls from interrupt handlers or before the scheduler starts.
4. Tick counter wraparound.
5. A task returning from its function, or overflowing its stack.
