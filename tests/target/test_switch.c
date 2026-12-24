/* Preemption on the real CPU: registers survive switches, the stack is aligned
 * at task entry, a task that never yields is still preempted, and a delay ends
 * on time. */
#include "target_check.h"

static uint32_t stacks[5][256];
static rtos_task_t tasks[5];

static volatile uint32_t loops[2], errors[2], spins, returned_ran;
/* Written from assembly, which the compiler cannot see. */
static volatile uint32_t entry_sp_low_bits __attribute__((used)) = 0xff;

/* Fills r4-r11 with values derived from seed and checks them for ever. A
 * switch that drops or mixes up a register shows up as an error. */
__attribute__((naked)) static void hammer(
    uint32_t seed __attribute__((unused)),
    volatile uint32_t *n __attribute__((unused)),
    volatile uint32_t *bad __attribute__((unused)))
{
    __asm volatile(
        "add r4, r0, #4\n  add r5, r0, #5\n  add r6, r0, #6\n"
        "add r7, r0, #7\n  add r8, r0, #8\n  add r9, r0, #9\n"
        "add r10, r0, #10\n add r11, r0, #11\n"
        "1:\n"
#define CHECK_REG(reg, k) \
        "sub r3, " reg ", r0\n cmp r3, #" k "\n bne 2f\n"
        CHECK_REG("r4", "4") CHECK_REG("r5", "5") CHECK_REG("r6", "6")
        CHECK_REG("r7", "7") CHECK_REG("r8", "8") CHECK_REG("r9", "9")
        CHECK_REG("r10", "10") CHECK_REG("r11", "11")
        "ldr r3, [r1]\n adds r3, #1\n str r3, [r1]\n"
        "b 1b\n"
        "2:\n"
        "ldr r3, [r2]\n adds r3, #1\n str r3, [r2]\n"
        "b 1b\n");
}

static void hammer_task(void *arg)
{
    unsigned i = (unsigned)(uintptr_t)arg;
    hammer(0x1000u * (i + 1), &loops[i], &errors[i]);
}

__attribute__((naked)) static void aligned_entry(void *arg __attribute__((unused)))
{
    __asm volatile("mov r0, sp\n and r0, r0, #7\n"
                   "ldr r1, =entry_sp_low_bits\n str r0, [r1]\n bx lr\n");
}

static void returning_task(void *arg)
{
    returned_ran = (uint32_t)(uintptr_t)arg;
}

static void checker(void *arg)
{
    (void)arg;
    rtos_tick_t before = rtos_now();
    CHECK(rtos_delay(200) == RTOS_OK);
    CHECK(rtos_now() - before == 200);

    CHECK(loops[0] > 100 && loops[1] > 100);
    CHECK(errors[0] == 0 && errors[1] == 0);
    CHECK(tasks[1].switches > 50 && tasks[2].switches > 50);
    /* Sizes of both parities, so that some stack tops are not already 8-byte
     * aligned. */
    for (size_t words = 253; words <= 256; words++) {
        entry_sp_low_bits = 0xff;
        CHECK(rtos_task_create(&tasks[3], "align", aligned_entry, NULL, 6,
                               stacks[3], words) == RTOS_OK);
        CHECK(entry_sp_low_bits == 0); /* it outranks us: it has run */
    }
    CHECK(returned_ran == 77);
    CHECK(tasks[3].state == RTOS_TASK_DONE && tasks[4].state == RTOS_TASK_DONE);
    say("loops %lu %lu\n", (unsigned long)loops[0], (unsigned long)loops[1]);
    finish("switch");
}

int main(void)
{
    rtos_init();
    rtos_task_create(&tasks[0], "check", checker, NULL, 5, stacks[0], 256);
    rtos_task_create(&tasks[1], "ham1", hammer_task, (void *)0, 2, stacks[1], 256);
    rtos_task_create(&tasks[2], "ham2", hammer_task, (void *)1, 2, stacks[2], 256);
    rtos_task_create(&tasks[4], "ret", returning_task, (void *)77, 3, stacks[4], 256);
    rtos_start();
    return 1;
}
