CROSS   ?= arm-none-eabi-
CC       = $(CROSS)gcc
HOSTCC  ?= gcc
QEMU    ?= qemu-system-arm
BUILD    = build

CPUFLAGS = -mcpu=cortex-m3 -mthumb
WARN     = -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes
INC      = -Iinclude -Ikernel -Iport/cortex_m3 -Ibsp/mps2 -Ilib -Iapp
CFLAGS   = $(CPUFLAGS) -std=c11 -O2 -g $(WARN) -ffunction-sections \
           -fdata-sections -fno-common $(INC) -MMD -MP
LDFLAGS  = $(CPUFLAGS) -T bsp/mps2/mps2.ld -nostartfiles \
           --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections

KERNEL_SRC = $(wildcard kernel/*.c)
TARGET_SRC = $(KERNEL_SRC) $(wildcard port/cortex_m3/*.c) \
             $(wildcard bsp/mps2/*.c) $(wildcard lib/*.c)
TARGET_OBJ = $(TARGET_SRC:%.c=$(BUILD)/%.o)

TARGET_TESTS = $(patsubst tests/target/%.c,$(BUILD)/tests/%.elf, \
               $(wildcard tests/target/test_*.c))

HOSTFLAGS = -std=c11 -g -O1 -Wall -Wextra -Werror -Wno-format-truncation \
            -fsanitize=address,undefined -fno-sanitize-recover=all \
            -Iinclude -Ikernel -Iport/cortex_m3 -Ilib -Itests/host
HOST_TESTS = $(patsubst tests/host/%.c,$(BUILD)/host/%, \
             $(wildcard tests/host/test_*.c))
HOST_DEPS  = $(KERNEL_SRC) $(wildcard lib/*.c tests/host/fake_*.c) \
             $(wildcard include/*.h kernel/*.h lib/*.h tests/host/*.h)

APP_OBJ = $(patsubst %.c,$(BUILD)/%.o,$(wildcard app/*.c))
APP     = $(BUILD)/rtos.elf

.PHONY: all run test test-host test-target test-shell test-diff test-stress \
        test-viewer clean

DIFF = $(BUILD)/tests/diff_runner.elf
SEEDS ?= 300
STRESS = $(BUILD)/tests/stress_runner.elf
STRESS_SEEDS ?= 60

all: $(APP) $(TARGET_TESTS) $(DIFF) $(STRESS)

# Type "help" at the prompt; "exit" or Ctrl-A X leaves QEMU.
run: $(APP)
	$(QEMU) -machine mps2-an385 -nographic -monitor none -serial stdio \
	    -semihosting-config enable=on,target=native -icount shift=5 \
	    -kernel $(APP)

test: test-host test-target test-shell test-diff test-stress

# Needs Python Playwright with Chromium; not part of "make test".
test-viewer: $(APP)
	@python3 tools/viewer_test.py --firmware $(APP)

test-diff: $(DIFF)
	@python3 tools/diff_test.py $(DIFF) --count $(SEEDS)

test-stress: $(STRESS)
	@python3 tools/stress_test.py $(STRESS) --count $(STRESS_SEEDS)

test-shell: $(APP)
	@python3 tools/shell_session.py $(APP) $(BUILD)/demo_output.txt

$(APP): $(APP_OBJ) $(TARGET_OBJ)
	$(CC) $(LDFLAGS) $^ -o $@

test-host: $(HOST_TESTS)
	@for t in $(HOST_TESTS); do echo "== $$t"; $$t || exit 1; done

test-target: $(TARGET_TESTS)
	@python3 tools/run_target_tests.py $(TARGET_TESTS)

$(BUILD)/host/%: tests/host/%.c $(HOST_DEPS)
	@mkdir -p $(@D)
	$(HOSTCC) $(HOSTFLAGS) $< $(KERNEL_SRC) \
	    $(wildcard lib/*.c tests/host/fake_*.c) -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/tests/%.elf: $(BUILD)/tests/target/%.o $(TARGET_OBJ)
	@mkdir -p $(@D)
	$(CC) $(LDFLAGS) $^ -o $@

clean:
	rm -rf $(BUILD)

.SECONDARY:
-include $(wildcard $(BUILD)/*/*.d $(BUILD)/*/*/*.d)
