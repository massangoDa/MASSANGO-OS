CLANG ?= clang
LD ?= ld
QEMU ?= qemu-system-x86_64

BUILD := build
BOOT_BIN := $(BUILD)/boot.bin
KERNEL_BIN := $(BUILD)/kernel.bin
IMAGE := $(BUILD)/massango.img
USB_IMAGE := $(BUILD)/massango-usb.img
UEFI_EFI := $(BUILD)/BOOTX64.EFI
UEFI_IMAGE := $(BUILD)/massango-uefi.img

.PHONY: all run run-usb clean check usb uefi run-uefi

all: $(IMAGE) $(USB_IMAGE)

usb: $(USB_IMAGE)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/boot.o: boot/boot.S | $(BUILD)
	$(CLANG) --target=i386-unknown-none -c $< -o $@

$(BUILD)/kernel.o: kernel/kernel.S | $(BUILD)
	$(CLANG) --target=i386-unknown-none -c $< -o $@

$(BOOT_BIN): $(BUILD)/boot.o
	$(LD) -m elf_i386 -Ttext=0x7c00 --oformat binary $< -o $@
	@test $$(stat -c%s $@) -eq 512 || { echo "boot.bin must be exactly 512 bytes"; exit 1; }

$(KERNEL_BIN): $(BUILD)/kernel.o
	$(LD) -m elf_i386 -Ttext=0x7e00 --oformat binary $< -o $@
	@test $$(stat -c%s $@) -le 8192 || { echo "kernel.bin exceeds the 8 KiB stage-2 limit"; exit 1; }

$(IMAGE): $(BOOT_BIN) $(KERNEL_BIN)
	dd if=/dev/zero of=$@ bs=512 count=2880 status=none
	dd if=$(BOOT_BIN) of=$@ bs=512 count=1 conv=notrunc status=none
	dd if=$(KERNEL_BIN) of=$@ bs=512 seek=1 conv=notrunc status=none

# 64 MiB raw disk image for writing to a USB stick in DD/raw mode.
$(USB_IMAGE): $(BOOT_BIN) $(KERNEL_BIN)
	dd if=/dev/zero of=$@ bs=512 count=131072 status=none
	dd if=$(BOOT_BIN) of=$@ bs=512 count=1 conv=notrunc status=none
	dd if=$(KERNEL_BIN) of=$@ bs=512 seek=1 conv=notrunc status=none

check: $(IMAGE) $(USB_IMAGE)
	@printf 'boot.bin:   %s bytes\n' "$$(stat -c%s $(BOOT_BIN))"
	@printf 'kernel.bin: %s bytes\n' "$$(stat -c%s $(KERNEL_BIN))"
	@printf 'image:      %s bytes\n' "$$(stat -c%s $(IMAGE))"
	@printf 'usb image:  %s bytes\n' "$$(stat -c%s $(USB_IMAGE))"
	@printf 'signature:  '
	@od -An -tx1 -j 510 -N 2 $(BOOT_BIN)

run: $(IMAGE)
	$(QEMU) -fda $(IMAGE) -boot a

run-usb: $(USB_IMAGE)
	$(QEMU) -drive file=$(USB_IMAGE),format=raw,if=none,id=massango-usb \
		-device qemu-xhci -device usb-storage,drive=massango-usb,bootindex=1

clean:
	rm -rf $(BUILD)

# UEFI edition: GOP graphical splash + shell, GPT disk with FAT16 ESP.
uefi: $(UEFI_IMAGE)

$(BUILD)/uefi-main.obj: uefi/main.c uefi/font.h | $(BUILD)
	$(CLANG) --target=x86_64-unknown-windows -ffreestanding -fno-stack-protector \
		-fshort-wchar -mno-red-zone -O2 -Wall -Wextra -c $< -o $@

$(UEFI_EFI): $(BUILD)/uefi-main.obj
	ld.lld -flavor link /subsystem:efi_application /entry:efi_main /out:$@ $<

$(UEFI_IMAGE): $(UEFI_EFI) tools/make_uefi_image.py USB-UEFI-WINDOWS.txt
	python3 tools/make_uefi_image.py $(UEFI_EFI) $@ USB-UEFI-WINDOWS.txt

# Needs OVMF firmware (OVMF_CODE/OVMF_VARS paths vary by distro).
run-uefi: $(UEFI_IMAGE)
	$(QEMU) -machine q35 -m 512 \
		-drive file=$(OVMF_CODE),format=raw,if=pflash,readonly=on \
		-drive file=$(OVMF_VARS),format=raw,if=pflash \
		-drive file=$(UEFI_IMAGE),format=raw,if=none,id=massango-usb \
		-device qemu-xhci -device usb-storage,drive=massango-usb,bootindex=1
