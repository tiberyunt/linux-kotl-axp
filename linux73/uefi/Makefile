ROOT := ../..
FW ?= $(abspath $(ROOT)/../kotl-firmware)
OUT := $(abspath $(ROOT)/build/linux73-uefi-loader)
CROSS ?= $(abspath $(ROOT)/toolchain/bin/alpha-linux-gnu-)
CC = $(CROSS)gcc
CFLAGS = -O2 -g -Wall -Wextra -Werror -std=gnu11 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-asynchronous-unwind-tables -mno-fp-regs -mcpu=ev67 -mlarge-data -G0 -DKOTL_NATIVE -I$(FW)/include -I$(FW)/firmware -I.
.PHONY: all
all: $(OUT)/BOOTAXP64.EFI $(OUT)/BADBOOT.EFI
$(OUT):
	mkdir -p $@
$(OUT)/entry.o: $(FW)/apps/entry.S $(FW)/firmware/kotl/ksi-call.S | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/lib.o: $(FW)/apps/lib.c | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/loader.o: loader.c boot.h | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/bad.o: loader.c boot.h | $(OUT)
	$(CC) $(CFLAGS) -DTEST_BAD_BOOT_VERSION=1 -c $< -o $@
$(OUT)/loader.elf: $(OUT)/entry.o $(OUT)/lib.o $(OUT)/loader.o
	$(CROSS)ld --emit-relocs -T $(FW)/firmware/kotl/apps.ld -o $@ $^
$(OUT)/bad.elf: $(OUT)/entry.o $(OUT)/lib.o $(OUT)/bad.o
	$(CROSS)ld --emit-relocs -T $(FW)/firmware/kotl/apps.ld -o $@ $^
$(OUT)/BOOTAXP64.EFI: $(OUT)/loader.elf
	python3 $(FW)/scripts/elf-to-pe.py $< $@ --base 0x101000000 --relocatable
$(OUT)/BADBOOT.EFI: $(OUT)/bad.elf
	python3 $(FW)/scripts/elf-to-pe.py $< $@ --base 0x101000000 --relocatable
