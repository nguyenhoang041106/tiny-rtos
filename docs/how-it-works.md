# How it works

## The idea

A microcontroller has one processor, which runs one thing at a time. An
operating system kernel makes it look as if several tasks run at once, by
switching between them. In a *real-time* kernel the rule for who runs is
strict and predictable: **the most urgent task that is able to run, runs.**

A task is a function with its own stack. It is in one of these states:

- **ready**: could run now (the running task is one of these)
- **sleeping**: waiting for a time
- **blocked**: waiting for a semaphore, queue or mutex
- **done**: its function returned

## Switching tasks

Everything a task is doing lives in the processor's registers and on its stack.
To switch, save the registers of one task and load those of another.

On Cortex-M, when an interrupt happens the hardware itself pushes eight
registers (r0-r3, r12, lr, pc, xPSR) onto the running task's stack. The kernel
only has to push the rest (r4-r11, plus the value that says how to return),
store the stack pointer in the task's control block, and do the reverse for
the next task. That is `PendSV_Handler` in `port/cortex_m3/port.c`.

Three exceptions do the work:

| Exception | Job |
|-----------|-----|
| SVC | starts the first task |
| SysTick | fires 1000 times a second: counts time, ends timeouts, time-slices |
| PendSV | does the switch |

PendSV has the lowest priority. Anything that decides a switch is needed only
*requests* it, and it happens after every other interrupt has finished. So a
switch never cuts an interrupt handler in half.

A task that has never run needs something to "return" to. `port_init_stack`
builds a fake saved frame whose program counter is the task's function.

## Choosing who runs

There is one list of ready tasks per priority (0 to 31), and a 32-bit word in
which bit *n* is set if list *n* is not empty. Finding the highest set bit is
one instruction (count leading zeros), so choosing the next task takes the same
time however many tasks exist.

Tasks of equal priority take turns. A task's turn ends at the first tick after
it had the processor. A task preempted by a more urgent one keeps its place at
the front of its list, so an interruption within a tick does not cost it its
turn. The turn still ends at that tick: if a more urgent task woke just before
every tick and the turn only ended for whoever was running at the tick, two
equal tasks would never swap, and one of them would never run.

Sleeping tasks are kept in a list sorted by wake time, so the tick only looks
at the front. The tick counter wraps around after about 49 days; times are
compared by subtracting and looking at the sign, which stays correct across the
wrap.

## Protecting the kernel's own data

The lists must not be changed by two things at once. The kernel raises
`BASEPRI`, which holds off interrupts of priority 0x80 and less urgent, while
it touches them. That is usually a few instructions, but copying a queue item,
creating a task and listing tasks take longer the bigger the item or stack.
Interrupts more urgent than 0x80 are never delayed by the kernel, and in
exchange must not call it; one that tries stops with a message. An interrupt's
priority is 0 (the most urgent) after reset, so set it before using the kernel
from a handler.

## Semaphores and queues

A **semaphore** is a count and a list of waiters. `wait` takes one or blocks;
`post` wakes the most urgent waiter, or adds one to the count. When there is a
waiter, the post goes straight to it, so a task that arrives later cannot take
it first.

A **queue** is a ring buffer with two lists: receivers waiting while it is
empty and senders waiting while it is full. Items are copied, so the sender may
reuse its variable at once.

The serial input is a real use: the receive interrupt puts characters into a
queue, and the shell task sleeps until one arrives.

## Mutexes and priority inversion

A **mutex** is a lock with an owner: only the task that locked it may unlock
it. Ownership is what makes priority inheritance possible, because the kernel
knows *who* is in the way.

**The problem.** L (low) holds a lock. H (high) wants it and blocks. M
(middle), which has nothing to do with the lock, becomes ready and preempts L.
Now H waits for M, which is less urgent than H, and for as long as M likes.
That is *unbounded priority inversion*. It caused repeated resets on the Mars
Pathfinder lander in 1997.

**The fix.** While H waits, L runs at H's priority. M can no longer preempt it,
so L finishes and unlocks, drops back to its own priority, and H runs. H now
waits only for the rest of L's work with the lock.

The details that make it correct:

- A task's effective priority is the highest of its own and that of the most
  urgent waiter on **each** mutex it holds. It is recalculated on release, so
  releasing one of two locks keeps the priority owed through the other.
- It passes along **chains**: if L itself waits for a mutex held by K, K is
  raised too.
- If H **gives up** (timeout), L loses the borrowed priority.
- A lock that would make tasks wait for each other in a circle returns
  `RTOS_ERR_DEADLOCK` instead of blocking.

A semaphore used as a lock cannot do any of this: it has no owner.

## Catching mistakes

Kernel objects and stacks must be `static` or global. `rtos_start` hands
`main`'s stack over to interrupts, so anything declared inside `main` is
overwritten. A finished task stays listed by `ps` until its memory is used
again; call `rtos_task_release` first if the memory is needed for something
else.

The memory protection unit (MPU) makes the lowest 32 bytes of the running
task's stack untouchable, and code memory read-only. Running off the end of a
stack, or writing through a null pointer, faults on the spot. The fault handler
prints what happened, which task and the address. For most faults it also prints
the program counter. A stack overflow usually has none, because the processor
had no room to save it, so the task's name is the lead. Turn a program counter
into a source line with:

```sh
arm-none-eabi-addr2line -e build/rtos.elf 0x<pc>
```

## How it was checked

A kernel bug usually appears only for one particular order of events, so the
tests try to control the order.

1. **On the PC.** The kernel reaches the processor only through a handful of
   functions in `port.h`. A fake version of them lets the kernel be compiled
   and tested natively with memory and undefined-behaviour checkers.
2. **In QEMU.** For what only a real Cortex-M can show: registers surviving a
   switch, stack alignment, interrupts, faults.
3. **Against a model.** `tools/model.py` is a second, much simpler scheduler in
   Python, written from the rules. Random task scripts run on both and the logs
   must be identical.
4. **Under interrupts.** Six tasks lock, wait and send at random while a timer
   interrupt, at random moments, calls the kernel too. Every tick the kernel's
   priorities and wait states are checked against each other.
5. **By hand.** The demo's 230 and 30 ticks follow from the arithmetic in the
   README.

Several tests were also checked the other way round: break the kernel on
purpose and see that they fail.

## Questions an interviewer may ask

**What makes this real-time? Is it fast?**
Real-time means predictable, not fast. The most urgent ready task always runs,
and choosing it takes constant time. Some operations still walk a list with
interrupts masked, so their time grows with the number of tasks.

**Preemptive or cooperative?**
Preemptive. A task is switched out as soon as a more urgent one is ready,
without its agreement.

**Why PendSV for the context switch, not SysTick?**
PendSV is a single place to switch that anything can ask for: a task, an
interrupt or the tick. The request is held until no other interrupt is being
served, so a switch happens once, last. The textbook reason is that a SysTick
made more urgent than other interrupts could preempt one, and switching tasks
from there would be wrong. Here SysTick has the same low priority as PendSV, so
the first reason is the one that applies.

**What are MSP and PSP?**
Two stack pointers. Tasks use the process stack pointer, interrupts use the
main one. Each task's stack then needs room for only one exception frame, not
for every nested interrupt.

**Why BASEPRI and not disabling all interrupts?**
So that an urgent interrupt that does not call the kernel keeps its latency.

**Why does the idle task exist?**
So there is always something to run. It sleeps the processor until the next
interrupt.

**What happens on a timeout that falls on the same tick as a release?**
Both are done with interrupts masked, so one goes first and the other sees the
result. If the tick goes first, the waiter has left the queue and gets
`RTOS_TIMEOUT`. If the release goes first, it cancels the timeout and the waiter
gets the lock. It never gets both.

**Semaphore or mutex?**
A mutex protects a resource and has an owner. A semaphore signals that
something happened or counts items, and anyone may post it.

**Priority inheritance or priority ceiling?**
Inheritance raises the owner only when someone more urgent actually waits.
Ceiling raises it as soon as it locks, to a level fixed in advance. That needs
every user of each lock to be known, and on one processor it also rules out
deadlock if no task blocks while holding a lock. Only inheritance is
implemented here.

**Does inheritance prevent deadlock?**
No. Two tasks taking two locks in opposite order still deadlock. This kernel
detects that at the second lock and returns an error.

**Can a mutex be locked from an interrupt?**
No. An interrupt is not a task, so it can neither own a lock nor wait.

**Can a low-priority task starve?**
Yes, if more urgent tasks never stop: that is what fixed priority means. Meeting deadlines
is the designer's job, by choosing priorities (for periodic tasks, shorter
period means higher priority) and checking the load.

**What happens if a task overflows its stack?**
The MPU guard faults and the handler names the task. A very large local array
can jump over the 32-byte guard. A second check at each switch looks at the
saved stack pointer and the lowest word of the stack, which catches some of
those, but not an array that is gone again before the next switch and did not
touch that word.

**What was a hard bug?**
Two, both worth telling. Equal-priority tasks could starve: a turn ended only
for the task running at the tick, so a more urgent task with the right timing
kept one of two equals at the front for ever. And a panic in a task sometimes
hung QEMU instead of exiting: the stack guard sat at the start of a 1 KB page,
and QEMU then could not read the exit request from that page. Turning the MPU
off before exiting fixed it.

**Why no `malloc`?**
Allocation can fail at run time and take an unpredictable time. All memory is
given by the caller and visible at link time.

**What would you add next?**
Software timers, event flags, priority ceiling, a tickless idle that sleeps
through unused ticks, the floating-point registers for a Cortex-M4F, and a run
on a physical board with a logic analyser to measure switch time.
