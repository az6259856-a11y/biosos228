# Makefile для UltraZumerskayaOS (BIOS boot)
# Требуется: nasm, gcc с поддержкой -m32, ld, qemu-system-x86_64 (для run)

CC      = gcc
CFLAGS  = -m32 -ffreestanding -nostdlib -fno-stack-protector -fno-pic -fno-pie -O2 -Wall -Wextra -I.
NASM    = nasm
BUILD   = build

OBJS = $(BUILD)/kernel.o $(BUILD)/framebuffer.o $(BUILD)/display.o $(BUILD)/font.o $(BUILD)/graphics.o

all: os.img

$(BUILD):
	mkdir -p $(BUILD)

# --- Загрузчик ---
$(BUILD)/boot.bin: boot/boot.asm | $(BUILD)
	$(NASM) -f bin -o $@ $<

# vesa.asm лежит в graphics/, подключается через -I
$(BUILD)/stage2.bin: boot/stage2/stage2.asm boot/stage2/disk.asm boot/stage2/e820.asm graphics/vesa.asm | $(BUILD)
	$(NASM) -f bin -I boot/stage2/ -I graphics/ -o $@ boot/stage2/stage2.asm

# --- Ядро ---
$(BUILD)/%.o: graphics/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/kernel.o: kernel.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/kernel.bin: $(OBJS) boot/linker.ld
	ld -m elf_i386 -T boot/linker.ld -o $@ $(OBJS)

# --- Образ диска: [boot | stage2 (LBA 1) | kernel (LBA 33)] ---
os.img: $(BUILD)/boot.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin
	dd if=/dev/zero of=$@ bs=512 count=4096
	dd if=$(BUILD)/boot.bin    of=$@ bs=512 seek=0  conv=notrunc
	dd if=$(BUILD)/stage2.bin  of=$@ bs=512 seek=1  conv=notrunc
	dd if=$(BUILD)/kernel.bin  of=$@ bs=512 seek=33 conv=notrunc

run: os.img
	qemu-system-x86_64 -drive format=raw,file=os.img

run-kvm: os.img
	qemu-system-x86_64 -enable-kvm -drive format=raw,file=os.img

clean:
	rm -rf $(BUILD) os.img

.PHONY: all run run-kvm clean
