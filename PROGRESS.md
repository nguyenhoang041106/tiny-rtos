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
