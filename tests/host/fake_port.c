#include "fake_port.h"

#include <stdlib.h>

#include "kernel.h"
#include "port.h"

int fake_panics;
const char *fake_panic_message;
const uint32_t *fake_guard;

static unsigned depth;
static int pending, started, in_isr, held;

static void run_pending_switch(void)
{
    if (pending && started && depth == 0 && !in_isr && !held) {
        pending = 0;
        kernel_switch();
    }
}

uint32_t port_enter_critical(void)
{
    return depth++;
}

void port_exit_critical(uint32_t previous)
{
    depth = previous;
    run_pending_switch();
}

void port_yield(void)
{
    pending = 1;
    run_pending_switch();
}

bool port_in_isr(void)
{
    return in_isr != 0;
}

bool port_interrupts_masked(void)
{
    return depth != 0;
}

void *port_init_stack(uint32_t *top, void (*entry)(void *), void *arg,
                      void (*on_return)(void))
{
    (void)entry;
    (void)arg;
    (void)on_return;
    return top - 17;
}

void port_start(void)
{
    started = 1;
    pending = 0;
    depth = 0;
    kernel_switch();
}

void port_set_guard(const uint32_t *guard)
{
    fake_guard = guard;
}

void port_panic(const char *message)
{
    fake_panics++;
    fake_panic_message = message;
}

void fake_reset(void)
{
    depth = 0;
    pending = started = in_isr = held = 0;
    fake_panics = 0;
    fake_panic_message = NULL;
    fake_guard = NULL;
    rtos_init();
}

void fake_isr_begin(void)
{
    in_isr = 1;
}

void fake_isr_end(void)
{
    in_isr = 0;
    run_pending_switch();
}

void fake_hold_switches(bool hold)
{
    held = hold;
    run_pending_switch();
}

void fake_tick(int count)
{
    while (count-- > 0) {
        fake_isr_begin();
        kernel_tick();
        fake_isr_end();
    }
}
