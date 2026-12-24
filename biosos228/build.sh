#!/usr/bin/env bash
# build.sh — сборка UltraZumerskayaOS (Linux/macOS/WSL)
# Использование:
#   ./build.sh              — авто-выбор тулчейна (llvm если есть, иначе gcc)
#   ./build.sh llvm         — принудительно LLVM (clang + ld.lld)
#   ./build.sh gcc          — принудительно GCC (gcc + ld)
#   ./build.sh [toolchain] run — после сборки запустить QEMU
#   ./build.sh clean        — удалить build/, os.img и UZOS-v*.img
set -euo pipefail
cd "$(dirname "$0")"

# --- clean ---
if [ "${1:-}" = "clean" ]; then
    rm -rf build os.img part.img UZOS-v*.img
    echo "Cleaned."
    exit 0
fi

# --- выбор тулчейна ---
TOOLCHAIN="${1:-auto}"
if [ "$TOOLCHAIN" = "auto" ]; then
    if command -v clang >/dev/null 2>&1 && command -v ld.lld >/dev/null 2>&1; then
        TOOLCHAIN="llvm"
    elif command -v gcc >/dev/null 2>&1 && command -v ld >/dev/null 2>&1; then
        TOOLCHAIN="gcc"
    else
        echo "ОШИБКА: не найден ни LLVM (clang+ld.lld), ни GCC (gcc+ld)"
        echo "  Debian/Ubuntu: sudo apt install nasm clang lld"
        echo "                 или: sudo apt install nasm gcc gcc-multilib"
        exit 1
    fi
fi

case "$TOOLCHAIN" in
    llvm) CC="clang"; LD="ld.lld"; LINKER_SCRIPT="boot/linker_lld.ld" ;;
    gcc)  CC="gcc";   LD="ld";     LINKER_SCRIPT="boot/linker.ld" ;;
    *)
        echo "Неизвестный тулчейн '$TOOLCHAIN'. Используй: llvm | gcc | auto"
        exit 1
        ;;
esac

echo "=== UltraZumerskayaOS build ($TOOLCHAIN) ==="

# --- проверка зависимостей ---
missing=0
for tool in nasm "$CC" "$LD" dd; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "ОШИБКА: не найден '$tool'"
        missing=1
    fi
done
if [ "$missing" -eq 1 ]; then
    [ "$TOOLCHAIN" = "llvm" ] && echo "Установи: sudo apt install nasm clang lld"
    [ "$TOOLCHAIN" = "gcc" ]  && echo "Установи: sudo apt install nasm gcc gcc-multilib"
    exit 1
fi

# --- проверка, что компилятор умеет i386 freestanding ---
if [ "$TOOLCHAIN" = "llvm" ]; then
    if ! echo 'int main(void){return 0;}' \
         | clang --target=i386-elf -ffreestanding -c -x c - -o /tmp/uzos_cc_test.o 2>/dev/null; then
        echo "ОШИБКА: clang не поддерживает --target=i386-elf"
        rm -f /tmp/uzos_cc_test.o; exit 1
    fi
else
    if ! echo 'int main(void){return 0;}' \
         | gcc -m32 -ffreestanding -c -x c - -o /tmp/uzos_cc_test.o 2>/dev/null; then
        echo "ОШИБКА: gcc не поддерживает -m32 (нужен gcc-multilib)"
        rm -f /tmp/uzos_cc_test.o; exit 1
    fi
fi
rm -f /tmp/uzos_cc_test.o

BUILD=build
IMAGE_VERSION=v20261224b
FLASH_IMAGE="UZOS-${IMAGE_VERSION}.img"
mkdir -p "$BUILD"
python3 tools/mkconfig.py boot.txt "$BUILD/boot_config.asm" "$BUILD/boot_config.h"

# --- 1. boot sector ---
echo "[1/6] boot sector (MBR)"
nasm -f bin -o "$BUILD/boot.bin" boot/boot.asm

# --- 2. stage2 ---
echo "[2/6] stage2"
nasm -f bin -I boot/stage2/ -I graphics/ -I "$BUILD/" \
     -o "$BUILD/stage2.bin" boot/stage2/stage2.asm

# --- 3. объекты ядра ---
echo "[3/6] kernel objects ($CC)"
if [ "$TOOLCHAIN" = "llvm" ]; then
    CFLAGS=(--target=i386-elf -march=i386 -ffreestanding -nostdlib
            -fno-stack-protector -fno-pic -fno-pie
            -mno-sse -mno-sse2 -mno-mmx -mno-80387
            -fno-asynchronous-unwind-tables
            -O2 -Wall -Wextra -I. -Ikernel
            -Ikernel/core -Ikernel/drivers -Ikernel/fs -Ikernel/ui -Ikernel/shell -Igraphics -I"$BUILD")
else
    CFLAGS=(-m32 -march=i386 -ffreestanding -nostdlib
            -fno-stack-protector -fno-pic -fno-pie
            -mno-sse -mno-sse2 -mno-mmx -mno-80387
            -fno-asynchronous-unwind-tables
            -O2 -Wall -Wextra -I. -Ikernel
            -Ikernel/core -Ikernel/drivers -Ikernel/fs -Ikernel/ui -Ikernel/shell -Igraphics -I"$BUILD")
fi

KERNEL_SRCS="kernel/core/kernel.c kernel/core/cpu.c kernel/core/idt.c kernel/core/pit.c \
             kernel/drivers/keyboard.c kernel/drivers/ata.c kernel/drivers/usb.c kernel/drivers/vga_text.c \
             kernel/fs/fat32.c \
             kernel/ui/menu.c kernel/ui/core_strip.c kernel/ui/settings.c kernel/ui/themes.c \
             kernel/shell/shell.c \
             graphics/framebuffer.c graphics/display.c graphics/ppm.c graphics/bmp.c graphics/avi.c graphics/font.c graphics/graphics.c"

for src in $KERNEL_SRCS; do
    obj="$BUILD/$(basename "${src%.c}").o"
    echo "      CC $src"
    "$CC" "${CFLAGS[@]}" -c -o "$obj" "$src"
done

# --- 4. ассемблерные объекты ядра ---
echo "[4/6] kernel asm (nasm -f elf32)"
nasm -f elf32 -o "$BUILD/entry.o" kernel/core/entry.asm
nasm -f elf32 -o "$BUILD/idt_asm.o" kernel/core/idt_asm.asm

# --- 5. линковка ---
echo "[5/6] link kernel ($LD)"
OBJS="$BUILD/entry.o $BUILD/kernel.o $BUILD/cpu.o $BUILD/idt.o $BUILD/pit.o $BUILD/keyboard.o \
      $BUILD/ata.o $BUILD/usb.o $BUILD/fat32.o $BUILD/menu.o $BUILD/core_strip.o $BUILD/settings.o \
      $BUILD/shell.o $BUILD/themes.o $BUILD/vga_text.o \
      $BUILD/idt_asm.o \
      $BUILD/framebuffer.o $BUILD/display.o $BUILD/ppm.o $BUILD/bmp.o $BUILD/avi.o $BUILD/font.o $BUILD/graphics.o"

if [ "$TOOLCHAIN" = "llvm" ]; then
    # lld не понимает OUTPUT_FORMAT(binary) в скрипте — передаём --oformat
    "$LD" -m elf_i386 --oformat binary -T "$LINKER_SCRIPT" -o "$BUILD/kernel.bin" $OBJS
else
    "$LD" -m elf_i386 -T "$LINKER_SCRIPT" -o "$BUILD/kernel.bin" $OBJS
fi

# --- 6. образ диска ---
echo "[6/6] os.img (MBR + stage2 + kernel + FAT32 partition)"

# --- размер и контрольная сумма ядра (LBA 32) ---
# Формат сектора (см. boot/stage2/stage2.asm):
#   +0 dword размер kernel.bin в байтах
#   +4 dword сумма всех байт (mod 2^32)
#   +8 dword 'KRNL'
#   +12 dword число секторов
KERNEL_SIZE=$(stat -c%s "$BUILD/kernel.bin" 2>/dev/null || stat -f%z "$BUILD/kernel.bin")
KERNEL_SECS=$(( (KERNEL_SIZE + 511) / 512 ))
if [ "$KERNEL_SECS" -gt 255 ]; then
    echo "ОШИБКА: kernel.bin больше 127 КБ ($KERNEL_SIZE байт)"
    exit 1
fi
KERNEL_SUM=$(od -An -v -tu1 "$BUILD/kernel.bin" \
             | awk '{for (i=1;i<=NF;i++) s=(s+$i)%4294967296} END{printf "%d", s+0}')
printf 'dd %d\ndd %d\ndd 0x4C4E524B\ndd %d\ntimes 496 db 0\n' \
       "$KERNEL_SIZE" "$KERNEL_SUM" "$KERNEL_SECS" > "$BUILD/ksize.asm"
nasm -f bin -o "$BUILD/ksize.bin" "$BUILD/ksize.asm"
echo "      kernel: $KERNEL_SIZE байт ($KERNEL_SECS секторов, LBA 33)"
echo "      metadata: LBA 32, sum=0x$(printf '%08X' "$KERNEL_SUM")"

PART_START=2048
PART_SIZE=131072
TOTAL=$((PART_START + PART_SIZE))

dd if=/dev/zero of=os.img bs=512 count=$TOTAL status=none
dd if="$BUILD/boot.bin"   of=os.img bs=512 seek=0  conv=notrunc status=none
dd if="$BUILD/stage2.bin" of=os.img bs=512 seek=1  conv=notrunc status=none
dd if="$BUILD/ksize.bin"  of=os.img bs=512 seek=32 conv=notrunc status=none
dd if="$BUILD/kernel.bin" of=os.img bs=512 seek=33 conv=notrunc status=none

# FAT32 раздел (опционально — нужен mkfs.vfat)
if command -v mkfs.vfat >/dev/null 2>&1; then
    dd if=/dev/zero of=part.img bs=512 count=$PART_SIZE status=none
    mkfs.vfat -F 32 -n UZOS part.img >/dev/null
    dd if=part.img of=os.img bs=512 seek=$PART_START conv=notrunc status=none
    rm -f part.img
    echo "      FAT32 partition formatted (LBA $PART_START)"
else
    echo "      [warn] mkfs.vfat не найден — FAT32 пропущен."
    echo "             shell-команды (create/read/ls) работать не будут."
    echo "             Установи: sudo apt install dosfstools"
fi

# Уникальное имя исключает случайную запись старого os.img из другой папки.
rm -f UZOS-v*.img
cp os.img "$FLASH_IMAGE"
echo ""
echo "Готово: os.img ($(stat -c%s os.img 2>/dev/null || stat -f%z os.img) байт)"
echo "ДЛЯ ЗАПИСИ: $FLASH_IMAGE ($(stat -c%s "$FLASH_IMAGE" 2>/dev/null || stat -f%z "$FLASH_IMAGE") байт)"
echo "В образе есть метка: UZOS BUILD 20261224B"
echo "Запуск: qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0"

# Образ уже собран; объектные файлы и промежуточные бинарники больше не нужны.
rm -rf "$BUILD"
echo "Временная папка build/ удалена."

# --- run ---
ARGS="${@:2}"
if [ "${1:-}" = "run" ] || [ "${2:-}" = "run" ]; then
    echo "Запуск QEMU..."
    exec qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0
fi
