#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

# Boot and recovery images whose kernel is the boot stub followed by the
# LZ4 compressed kernel, which S-BOOT can't boot by itself, and 4 zero
# bytes that mark its end.

BOOTSTUB_DIR := $(DEVICE_PATH)/bootstub
BOOTSTUB_OUT := $(PRODUCT_OUT)/obj/BOOTSTUB

BOOTSTUB_SRCS := $(addprefix $(BOOTSTUB_DIR)/,start.S stub.c lz4.c fdt.c)
BOOTSTUB_DEPS := $(BOOTSTUB_SRCS) $(BOOTSTUB_DIR)/stub.h $(BOOTSTUB_DIR)/stub.lds
BOOTSTUB_ELF := $(BOOTSTUB_OUT)/bootstub.elf
BOOTSTUB_BIN := $(BOOTSTUB_OUT)/bootstub.bin
BOOTSTUB_KERNEL := $(BOOTSTUB_OUT)/kernel

BOOTSTUB_CLANG := $(TARGET_KERNEL_CLANG_PATH)/bin/clang
BOOTSTUB_OBJCOPY := $(TARGET_KERNEL_CLANG_PATH)/bin/llvm-objcopy

# Freestanding, and safe to run with the MMU off: no FP/SIMD registers
# (they may trap), no unaligned accesses, and only PC-relative addressing
BOOTSTUB_CFLAGS := \
    --target=aarch64-none-elf \
    -O2 \
    -Wall \
    -Werror \
    -ffreestanding \
    -fno-builtin \
    -fno-pic \
    -fno-pie \
    -fno-jump-tables \
    -fno-stack-protector \
    -fno-asynchronous-unwind-tables \
    -mcmodel=small \
    -mgeneral-regs-only \
    -mstrict-align \
    -nostdlib \
    -static \
    -fuse-ld=lld \
    -Wl,--no-dynamic-linker \
    -Wl,-T,$(BOOTSTUB_DIR)/stub.lds

$(BOOTSTUB_ELF): $(BOOTSTUB_DEPS)
	$(call pretty,"Boot stub: $@")
	$(hide) mkdir -p $(dir $@)
	$(hide) $(BOOTSTUB_CLANG) $(BOOTSTUB_CFLAGS) -o $@ $(BOOTSTUB_SRCS)

$(BOOTSTUB_BIN): $(BOOTSTUB_ELF)
	$(hide) $(BOOTSTUB_OBJCOPY) -O binary $< $@

$(BOOTSTUB_KERNEL): $(BOOTSTUB_BIN) $(INSTALLED_KERNEL_TARGET)
	$(hide) cat $(BOOTSTUB_BIN) $(INSTALLED_KERNEL_TARGET) > $@
	$(hide) printf '\000\000\000\000' >> $@

.PHONY: bootstub
bootstub: $(BOOTSTUB_KERNEL)

# The --kernel given last is the one mkbootimg uses, so it overrides the
# one INTERNAL_RECOVERYIMAGE_ARGS has for custom boot image makefiles
ifneq ($(INSTALLED_BOOTIMAGE_TARGET),)
$(INSTALLED_BOOTIMAGE_TARGET): $(MKBOOTIMG) $(INTERNAL_BOOTIMAGE_FILES) $(BOOTSTUB_KERNEL)
	$(call pretty,"Target boot image: $@")
	$(hide) $(MKBOOTIMG) $(INTERNAL_BOOTIMAGE_ARGS) $(INTERNAL_MKBOOTIMG_VERSION_ARGS) \
		$(BOARD_MKBOOTIMG_ARGS) --kernel $(BOOTSTUB_KERNEL) --output $@
	$(call assert-max-image-size,$@,$(BOARD_BOOTIMAGE_PARTITION_SIZE))
endif

ifneq ($(INSTALLED_RECOVERYIMAGE_TARGET),)
$(INSTALLED_RECOVERYIMAGE_TARGET): $(recoveryimage-deps) $(BOOTSTUB_KERNEL)
	$(call pretty,"Target recovery image: $@")
	$(hide) $(MKBOOTIMG) $(INTERNAL_RECOVERYIMAGE_ARGS) $(INTERNAL_MKBOOTIMG_VERSION_ARGS) \
		$(BOARD_RECOVERY_MKBOOTIMG_ARGS) --kernel $(BOOTSTUB_KERNEL) --output $@
	$(call assert-max-image-size,$@,$(BOARD_RECOVERYIMAGE_PARTITION_SIZE))
endif
