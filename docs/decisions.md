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
