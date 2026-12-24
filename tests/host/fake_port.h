/* A stand-in for the CPU port so the kernel can run on the PC. Tasks never
 * execute; a "switch" just changes which task the kernel calls current, and
 * the test then acts as that task. */
#ifndef FAKE_PORT_H
#define FAKE_PORT_H

#include "rtos.h"

extern int fake_panics;
extern const char *fake_panic_message;
extern const uint32_t *fake_guard; /* last stack guard set */

void fake_reset(void);       /* fresh kernel */
void fake_tick(int count);   /* tick interrupts */
void fake_isr_begin(void);
void fake_isr_end(void);     /* performs any pending switch */
/* While held, a requested switch stays pending, as it does while an interrupt
 * is served ahead of it. */
void fake_hold_switches(bool hold);

#endif
