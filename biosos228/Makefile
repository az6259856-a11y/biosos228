# Makefile для UltraZumerskayaOS (BIOS boot)
# Тулчейн: LLVM (по умолчанию) или GCC
#   make          — авто-выбор (llvm если есть, иначе gcc)
#   make TOOLCHAIN=llvm
#   make TOOLCHAIN=gcc
#   make run      — собрать и запустить QEMU

TOOLCHAIN ?= auto

ifeq ($(TOOLCHAIN),auto)
  ifneq ($(shell command -v clang 2>/dev/null),)
    ifneq ($(shell command -v ld.lld 2>/dev/null),)
      TOOLCHAIN := llvm
    else
      TOOLCHAIN := gcc
    endif
  else
    TOOLCHAIN := gcc
  endif
endif

ifeq ($(TOOLCHAIN),llvm)
  CC      = clang
  LD      = ld.lld
  LDFLAGS = -m elf_i386 --oformat binary
  CFLAGS  = --target=i386-elf -march=i386 -ffreestanding -nostdlib \
            -fno-stack-protector -fno-pic -fno-pie \
            -mno-sse -mno-sse2 -mno-mmx -mno-80387 \
            -fno-asynchronous-unwind-tables \
            -O2 -Wall -Wextra -I. -Ikernel
  LINKER  = boot/linker_lld.ld
else
  CC      = gcc
  LD      = ld
  LDFLAGS = -m elf_i386
  CFLAGS  = -m32 -march=i386 -ffreestanding -nostdlib \
            -fno-stack-protector -fno-pic -fno-pie \
            -mno-sse -mno-sse2 -mno-mmx -mno-80387 \
            -fno-asynchronous-unwind-tables \
            -O2 -Wall -Wextra -I. -Ikernel
  LINKER  = boot/linker.ld
endif

NASM    = nasm
BUILD   = build

OBJS = $(BUILD)/kernel.o $(BUILD)/idt.o $(BUILD)/pit.o $(BUILD)/keyboard.o \
       $(BUILD)/ata.o $(BUILD)/fat32.o $(BUILD)/menu.o $(BUILD)/settings.o \
       $(BUILD)/shell.o $(BUILD)/themes.o $(BUILD)/vga_text.o \
       $(BUILD)/idt_asm.o \
       $(BUILD)/framebuffer.o $(BUILD)/display.o $(BUILD)/font.o $(BUILD)/graphics.o

KERNEL_C = kernel/kernel.c kernel/idt.c kernel/pit.c kernel/keyboard.c \
           kernel/ata.c kernel/fat32.c kernel/menu.c kernel/settings.c \
           kernel/shell.c kernel/themes.c kernel/vga_text.c \
           graphics/framebuffer.c graphics/display.c graphics/font.c graphics/graphics.c

all: os.img
	@echo "Toolchain: $(TOOLCHAIN)"

$(BUILD):
	mkdir -p $(BUILD)

# --- Загрузчик ---
$(BUILD)/boot.bin: boot/boot.asm | $(BUILD)
	$(NASM) -f bin -o $@ $<

$(BUILD)/stage2.bin: boot/stage2/stage2.asm boot/stage2/disk.asm boot/stage2/e820.asm graphics/vesa.asm | $(BUILD)
	$(NASM) -f bin -I boot/stage2/ -I graphics/ -o $@ boot/stage2/stage2.asm

# --- Ядро: C ---
$(BUILD)/%.o: kernel/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: graphics/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

# --- Ядро: asm ---
$(BUILD)/idt_asm.o: kernel/idt_asm.asm | $(BUILD)
	$(NASM) -f elf32 -o $@ $<

$(BUILD)/kernel.bin: $(OBJS) $(LINKER)
	$(LD) $(LDFLAGS) -T $(LINKER) -o $@ $(OBJS)

# --- Образ диска ---
os.img: $(BUILD)/boot.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin
	dd if=/dev/zero of=$@ bs=512 count=133120
	dd if=$(BUILD)/boot.bin   of=$@ bs=512 seek=0  conv=notrunc
	dd if=$(BUILD)/stage2.bin of=$@ bs=512 seek=1  conv=notrunc
	dd if=$(BUILD)/kernel.bin of=$@ bs=512 seek=33 conv=notrunc
	@if command -v mkfs.vfat >/dev/null 2>&1; then \
		dd if=/dev/zero of=part.img bs=512 count=131072 status=none; \
		mkfs.vfat -F 32 -n UZOS part.img >/dev/null; \
		dd if=part.img of=$@ bs=512 seek=2048 conv=notrunc status=none; \
		rm -f part.img; \
		echo "FAT32 partition formatted (LBA 2048)"; \
	else \
		echo "[warn] mkfs.vfat not found — FAT32 skipped"; \
	fi

run: os.img
	qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0

clean:
	rm -rf $(BUILD) os.img part.img

.PHONY: all run clean
