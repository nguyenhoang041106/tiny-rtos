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

.PHONY: all test test-host test-target clean

all: $(TARGET_TESTS)

test: test-host test-target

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
