# Progress

## Milestone 0: boot and test harness (done)
- Toolchain: arm-none-eabi-gcc 13.2.1, QEMU 8.2.2, machine `mps2-an385`.
- Boot, serial output, exit status through semihosting.
- `make test` runs PC tests (AddressSanitizer, UBSan) and QEMU tests.
- Checked: formatting output equals the C library's `snprintf` (23 checks); boot
  test passes in QEMU.
