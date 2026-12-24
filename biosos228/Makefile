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
            -O2 -Wall -Wextra -I. -Ikernel \
            -Ikernel/core -Ikernel/drivers -Ikernel/fs -Ikernel/ui -Ikernel/shell -Igraphics -I$(BUILD)
  LINKER  = boot/linker_lld.ld
else
  CC      = gcc
  LD      = ld
  LDFLAGS = -m elf_i386
  CFLAGS  = -m32 -march=i386 -ffreestanding -nostdlib \
            -fno-stack-protector -fno-pic -fno-pie \
            -mno-sse -mno-sse2 -mno-mmx -mno-80387 \
            -fno-asynchronous-unwind-tables \
            -O2 -Wall -Wextra -I. -Ikernel \
            -Ikernel/core -Ikernel/drivers -Ikernel/fs -Ikernel/ui -Ikernel/shell -Igraphics -I$(BUILD)
  LINKER  = boot/linker.ld
endif

NASM    = nasm
BUILD   = build
IMAGE_VERSION = v20261224b
FLASH_IMAGE = UZOS-$(IMAGE_VERSION).img

OBJS = $(BUILD)/entry.o $(BUILD)/kernel.o $(BUILD)/cpu.o $(BUILD)/idt.o $(BUILD)/pit.o $(BUILD)/keyboard.o \
       $(BUILD)/ata.o $(BUILD)/usb.o $(BUILD)/fat32.o $(BUILD)/menu.o $(BUILD)/core_strip.o $(BUILD)/settings.o \
       $(BUILD)/shell.o $(BUILD)/themes.o $(BUILD)/vga_text.o \
       $(BUILD)/idt_asm.o \
       $(BUILD)/framebuffer.o $(BUILD)/display.o $(BUILD)/ppm.o $(BUILD)/bmp.o $(BUILD)/avi.o $(BUILD)/font.o $(BUILD)/graphics.o

KERNEL_C = kernel/core/kernel.c kernel/core/cpu.c kernel/core/idt.c kernel/core/pit.c \
           kernel/drivers/keyboard.c kernel/drivers/ata.c kernel/drivers/usb.c kernel/drivers/vga_text.c \
           kernel/fs/fat32.c \
           kernel/ui/menu.c kernel/ui/core_strip.c kernel/ui/settings.c kernel/ui/themes.c \
           kernel/shell/shell.c \
           graphics/framebuffer.c graphics/display.c graphics/ppm.c graphics/bmp.c graphics/avi.c graphics/font.c graphics/graphics.c

all: os.img
	@echo "Toolchain: $(TOOLCHAIN)"

$(BUILD):
	mkdir -p $(BUILD)
	python3 tools/mkconfig.py boot.txt $(BUILD)/boot_config.asm $(BUILD)/boot_config.h

# --- Загрузчик ---
$(BUILD)/boot.bin: boot/boot.asm | $(BUILD)
	$(NASM) -f bin -o $@ $<

$(BUILD)/stage2.bin: boot/stage2/stage2.asm boot/stage2/disk.asm boot/stage2/e820.asm graphics/vesa.asm boot.txt tools/mkconfig.py | $(BUILD)
	$(NASM) -f bin -I boot/stage2/ -I graphics/ -I $(BUILD) -o $@ boot/stage2/stage2.asm

# --- Ядро: C ---
$(BUILD)/%.o: kernel/core/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: kernel/drivers/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: kernel/fs/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: kernel/ui/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: kernel/shell/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: graphics/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

# --- Ядро: asm ---
$(BUILD)/entry.o: kernel/core/entry.asm | $(BUILD)
	$(NASM) -f elf32 -o $@ $<

$(BUILD)/idt_asm.o: kernel/core/idt_asm.asm | $(BUILD)
	$(NASM) -f elf32 -o $@ $<

$(BUILD)/kernel.bin: $(OBJS) $(LINKER)
	$(LD) $(LDFLAGS) -T $(LINKER) -o $@ $(OBJS)

# --- Метаданные ядра (LBA 32): размер + сумма + магия ---
$(BUILD)/ksize.bin: $(BUILD)/kernel.bin | $(BUILD)
	@SZ=$$(wc -c < $<); S=$$(( (SZ + 511) / 512 )); \
	if [ $$S -gt 255 ]; then echo "ERROR: kernel too big"; exit 1; fi; \
	SUM=$$(od -An -v -tu1 $< | awk '{for (i=1;i<=NF;i++) s=(s+$$i)%4294967296} END{printf "%d", s+0}'); \
	printf 'dd %d\ndd %d\ndd 0x4C4E524B\ndd %d\ntimes 496 db 0\n' \
	       $$SZ $$SUM $$S > $(BUILD)/ksize.asm; \
	$(NASM) -f bin -o $@ $(BUILD)/ksize.asm

os.img: $(BUILD)/boot.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin $(BUILD)/ksize.bin
	dd if=/dev/zero of=$@ bs=512 count=133120
	dd if=$(BUILD)/boot.bin   of=$@ bs=512 seek=0  conv=notrunc
	dd if=$(BUILD)/stage2.bin of=$@ bs=512 seek=1  conv=notrunc
	dd if=$(BUILD)/ksize.bin  of=$@ bs=512 seek=32 conv=notrunc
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
	rm -f UZOS-v*.img
	cp $@ $(FLASH_IMAGE)
	@echo "FLASH THIS: $(FLASH_IMAGE)"
	@echo "Image contains: UZOS BUILD 20261224B"
	rm -rf $(BUILD)
	echo "Temporary $(BUILD)/ removed."

run: os.img
	qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0

clean:
	rm -rf $(BUILD) os.img $(FLASH_IMAGE) UZOS-v*.img part.img

.PHONY: all run clean
