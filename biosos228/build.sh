#!/usr/bin/env bash
# build.sh — сборка UltraZumerskayaOS (Linux/macOS/WSL)
# Использование:
#   ./build.sh              — авто-выбор тулчейна (llvm если есть, иначе gcc)
#   ./build.sh llvm         — принудительно LLVM (clang + ld.lld)
#   ./build.sh gcc          — принудительно GCC (gcc + ld)
#   ./build.sh [toolchain] run — после сборки запустить QEMU
#   ./build.sh clean        — удалить build/ и os.img
set -euo pipefail
cd "$(dirname "$0")"

# --- clean ---
if [ "${1:-}" = "clean" ]; then
    rm -rf build os.img part.img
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
mkdir -p "$BUILD"

# --- 1. boot sector ---
echo "[1/6] boot sector (MBR)"
nasm -f bin -o "$BUILD/boot.bin" boot/boot.asm

# --- 2. stage2 ---
echo "[2/6] stage2"
nasm -f bin -I boot/stage2/ -I graphics/ \
     -o "$BUILD/stage2.bin" boot/stage2/stage2.asm

# --- 3. объекты ядра ---
echo "[3/6] kernel objects ($CC)"
if [ "$TOOLCHAIN" = "llvm" ]; then
    CFLAGS=(--target=i386-elf -march=i386 -ffreestanding -nostdlib
            -fno-stack-protector -fno-pic -fno-pie
            -mno-sse -mno-sse2 -mno-mmx -mno-80387
            -fno-asynchronous-unwind-tables
            -O2 -Wall -Wextra -I. -Ikernel)
else
    CFLAGS=(-m32 -march=i386 -ffreestanding -nostdlib
            -fno-stack-protector -fno-pic -fno-pie
            -mno-sse -mno-sse2 -mno-mmx -mno-80387
            -fno-asynchronous-unwind-tables
            -O2 -Wall -Wextra -I. -Ikernel)
fi

KERNEL_SRCS="kernel/kernel.c kernel/idt.c kernel/pit.c kernel/keyboard.c \
             kernel/ata.c kernel/fat32.c kernel/menu.c kernel/settings.c \
             kernel/shell.c kernel/themes.c kernel/vga_text.c \
             graphics/framebuffer.c graphics/display.c graphics/font.c graphics/graphics.c"

for src in $KERNEL_SRCS; do
    obj="$BUILD/$(basename "${src%.c}").o"
    echo "      CC $src"
    "$CC" "${CFLAGS[@]}" -c -o "$obj" "$src"
done

# --- 4. ассемблерные объекты ядра ---
echo "[4/6] kernel asm (nasm -f elf32)"
nasm -f elf32 -o "$BUILD/idt_asm.o" kernel/idt_asm.asm

# --- 5. линковка ---
echo "[5/6] link kernel ($LD)"
OBJS="$BUILD/kernel.o $BUILD/idt.o $BUILD/pit.o $BUILD/keyboard.o \
      $BUILD/ata.o $BUILD/fat32.o $BUILD/menu.o $BUILD/settings.o \
      $BUILD/shell.o $BUILD/themes.o $BUILD/vga_text.o \
      $BUILD/idt_asm.o \
      $BUILD/framebuffer.o $BUILD/display.o $BUILD/font.o $BUILD/graphics.o"

if [ "$TOOLCHAIN" = "llvm" ]; then
    # lld не понимает OUTPUT_FORMAT(binary) в скрипте — передаём --oformat
    "$LD" -m elf_i386 --oformat binary -T "$LINKER_SCRIPT" -o "$BUILD/kernel.bin" $OBJS
else
    "$LD" -m elf_i386 -T "$LINKER_SCRIPT" -o "$BUILD/kernel.bin" $OBJS
fi

# --- 6. образ диска ---
echo "[6/6] os.img (MBR + stage2 + kernel + FAT32 partition)"
PART_START=2048
PART_SIZE=131072
TOTAL=$((PART_START + PART_SIZE))

dd if=/dev/zero of=os.img bs=512 count=$TOTAL status=none
dd if="$BUILD/boot.bin"   of=os.img bs=512 seek=0  conv=notrunc status=none
dd if="$BUILD/stage2.bin" of=os.img bs=512 seek=1  conv=notrunc status=none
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

echo ""
echo "Готово: os.img ($(stat -c%s os.img 2>/dev/null || stat -f%z os.img) байт)"
echo "Запуск: qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0"

# --- run ---
ARGS="${@:2}"
if [ "${1:-}" = "run" ] || [ "${2:-}" = "run" ]; then
    echo "Запуск QEMU..."
    exec qemu-system-x86_64 -drive format=raw,file=os.img,if=ide,index=0
fi
