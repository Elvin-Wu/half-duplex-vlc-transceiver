# Tool paths can be overridden without changing the project.
TOOLCHAIN ?= gcc
FIRMWARE := build/vlc-g431kb-600baud
ifeq ($(TOOLCHAIN),clang)
ARMCC ?= clang
ARMLD ?= ld.lld
OBJCOPY ?= llvm-objcopy
TARGET_FLAGS := --target=arm-none-eabi
LINK_FLAGS := -T firmware/stm32g431kb.ld --gc-sections -Map $(FIRMWARE).map
else
ARMCC ?= arm-none-eabi-gcc
ARMLD ?= $(ARMCC)
OBJCOPY ?= arm-none-eabi-objcopy
TARGET_FLAGS :=
LINK_FLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -nostdlib -Wl,-T,firmware/stm32g431kb.ld,--gc-sections,-Map,$(FIRMWARE).map
endif

HOSTCC ?= cc
SOURCES := $(wildcard firmware/*.c)
OBJECTS := $(patsubst firmware/%.c,build/%.o,$(SOURCES))
CFLAGS := -std=gnu11 -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -Os -g -ffreestanding -fno-builtin -fno-stack-protector -fdata-sections -ffunction-sections -Wall -Wextra -Werror

.PHONY: all test clean
all: $(FIRMWARE).hex

build:
	mkdir -p build

build/%.o: firmware/%.c $(wildcard firmware/*.h) Makefile | build
	$(ARMCC) $(TARGET_FLAGS) $(CFLAGS) -c $< -o $@

$(FIRMWARE).elf: $(OBJECTS) firmware/stm32g431kb.ld Makefile
	$(ARMLD) $(LINK_FLAGS) $(OBJECTS) -o $@

$(FIRMWARE).hex: $(FIRMWARE).elf
	$(OBJCOPY) -O ihex $< $@

build/test_link: firmware/link.c firmware/link.h tests/test_link.c | build
	$(HOSTCC) -std=c11 -O2 -Wall -Wextra -Werror -Ifirmware firmware/link.c tests/test_link.c -o $@

test: build/test_link
	build/test_link

clean:
	rm -rf build
