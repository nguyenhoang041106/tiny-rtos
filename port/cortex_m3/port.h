/* What the kernel needs from the CPU. tests/host/fake_port.c implements the
 * same functions for running the kernel on a PC. */
#ifndef PORT_H
#define PORT_H

#include <stdbool.h>
#include <stdint.h>

/* Masks every interrupt that may call the kernel; returns the old mask. */
uint32_t port_enter_critical(void);
void port_exit_critical(uint32_t previous);
/* Asks for a context switch. It happens once interrupts are unmasked and no
 * other handler is active. */
void port_yield(void);
bool port_in_isr(void);
bool port_interrupts_masked(void);
/* Builds the frame that makes the first switch to a task call entry(arg). */
void *port_init_stack(uint32_t *top, void (*entry)(void *), void *arg,
                      void (*on_return)(void));
/* Starts the tick and runs kernel_current, unmasking interrupts as it does.
 * Called inside a critical section. Does not return on hardware. */
void port_start(void);
/* Forbids all access to the 32 bytes at `guard`, which is 32-byte aligned. */
void port_set_guard(const uint32_t *guard);
void port_panic(const char *message);

#endif
