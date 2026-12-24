# Decisions

Each entry: what was chosen, and why. All of them are open to change.

1. **Board: QEMU `mps2-an385` (Cortex-M3).** QEMU models its UART, SysTick,
   PendSV and MPU. M3 has no floating point unit, so the first context switch
   stays short enough to explain.
2. **Static memory only.** The caller supplies every task stack and object. No
   heap means no allocation failures at run time and no fragmentation.
3. **Larger number means higher priority.** Matches how it is said aloud. Note
   that Cortex-M interrupt priorities run the other way.
4. **Ready lists plus a bitmap.** Picking the next task is one count-leading-
   zeros instruction, whatever the number of tasks.
5. **Critical sections use BASEPRI, not PRIMASK.** Interrupts that never call
   the kernel can be given a more urgent level and are not delayed by it.
6. **Semaphores have no owner and never inherit; mutexes do both.** Anyone may
   post a semaphore, so there is no single task whose priority could be raised.
7. **Mutexes are not recursive.** Locking twice returns an error. A recursive
   lock tends to hide unclear ownership.
8. **Inheritance can be switched off per mutex.** Only so the demo can show the
   failure with the same code.
9. **Release hands the object to the first waiter.** The releasing task cannot
   retake it before the waiter runs, so a waiter cannot starve that way.
10. **Time slice of one tick.** Simple to state and to model.
11. **A hardware seam (`port.h`) with a fake port for PC tests.** Most kernel
    bugs are list and priority bugs, which are far easier to find on the PC.

## 12. Stack overflow is caught by the MPU, not only checked at switches

The check at each context switch notices an overflow after the damage is
done, and only if the task gets to switch: a runaway recursion reached a
hard fault first. Each stack now gives up its lowest 32-byte block as a guard
with no access, moved to the running task at every switch. The same unit
makes code memory read-only, so a null pointer write faults.

Costs: up to 60 bytes per stack (the minimum stack went from 48 to 64 words)
and two register writes per switch. A function with a local array larger than
the guard can still jump over it. The switch-time check stays and catches some
of those, not all. The interrupt stack has no guard. Privileged tasks can reprogram the MPU, so this
catches mistakes, not hostile code.

## 13. A turn ends at the first tick after the task ran

The first version ended a turn only for the task that was running when the tick
arrived. A more urgent task that woke just before each tick then left two equal
tasks in the same order for ever, and the second never ran. Now each tick moves
on, at every priority, the front task if it had the processor since the last
tick. Cost: a task preempted early in a tick can lose most of that turn. The
Python model was changed to the same rule.

## 14. A finished task stays listed until its memory is reused or released

Removing it on exit would make `ps` forget what ran. But a task block that is
still linked cannot safely become something else, so `rtos_task_release`
unlinks it. A task cannot be created over one that has not finished switching
out, which an interrupt could otherwise do.

## 15. A kernel call from a too-urgent interrupt stops the system

An interrupt more urgent than the kernel's mask could change a list while the
kernel is halfway through changing it, and the damage would show up much later.
The kernel checks the caller's priority and stops with a message. The mask is
written with `BASEPRI_MAX`, so entering a critical section never lowers a level
the caller had already raised.

## 16. A stress test with a real timer interrupt

The host tests and the model comparison cannot see a missing lock, because
nothing in them interrupts the kernel at an arbitrary instruction. A hardware
timer with random periods does. With QEMU counting instructions, a failing seed
fails the same way every time. It was checked by removing the lock around the
switch (12 of 60 seeds failed) and around the tick (16 of 60).

## 17. The viewer rejects a trace it cannot read completely

A chart drawn from half a trace looks as trustworthy as a whole one, so a
missing end line or a garbled line is an error, and the previous charts stay.
