#!/usr/bin/env bash
# build.sh — сборка UltraZumerskayaOS (Linux/macOS), тулчейн LLVM
# Использование: ./build.sh [run|clean]
set -euo pipefail
cd "$(dirname "$0")"

echo "=== UltraZumerskayaOS build (LLVM) ==="

# --- Проверка зависимостей ---
missing=0
for tool in nasm clang ld.lld dd; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "ОШИБКА: не найден '$tool'"
        missing=1
    fi
done
if [ "$missing" -eq 1 ]; then
    echo "Установи недостающее, например:"
    echo "  Debian/Ubuntu: sudo apt install nasm clang lld qemu-system-x86"
    echo "  Fedora:        sudo dnf install nasm clang lld qemu-system-x86"
    echo "  Arch:          sudo pacman -S nasm clang lld qemu-system-x86"
    exit 1
fi

# Проверка, что clang умеет i386-elf
if ! echo 'int main(void){return 0;}' \
     | clang --target=i386-elf -ffreestanding -c -x c - -o /tmp/uzos_llvm_test.o 2>/dev/null; then
    echo "ОШИБКА: clang не поддерживает --target=i386-elf"
    rm -f /tmp/uzos_llvm_test.o
    exit 1
fi
rm -f /tmp/uzos_llvm_test.o

BUILD=build
mkdir -p "$BUILD"

# --- 1. boot sector ---
echo "[1/5] boot sector"
nasm -f bin -o "$BUILD/boot.bin" boot/boot.asm

# --- 2. stage2 ---
echo "[2/5] stage2"
nasm -f bin -I boot/stage2/ -I graphics/ \
     -o "$BUILD/stage2.bin" boot/stage2/stage2.asm

# --- 3. ядро (объекты) ---
echo "[3/5] kernel objects (clang)"
# -mno-sse/-mno-sse2/-mno-mmx — критично: не даём clang вставить
# SSE/MMX-инструкции, которые упадут в PM без CR4.OSFXSR/OSXMMEXCPT
# (в pm_start CR4 выставляется только для PAE/PGE, не для SSE!).
# -mno-red-zone — защита от clobber под нашим стеком (хотя для i386 не критично).
# -fno-pic/-fno-pie — плоская модель, без GOT/PLT.
CFLAGS=(--target=i386-elf -march=i386 -ffreestanding -nostdlib
        -fno-stack-protector -fno-pic -fno-pie
        -mno-sse -mno-sse2 -mno-mmx -mno-80387
        -fno-asynchronous-unwind-tables
        -O2 -Wall -Wextra -I.)

for src in kernel.c graphics/framebuffer.c graphics/display.c graphics/font.c graphics/graphics.c; do
    obj="$BUILD/$(basename "${src%.c}").o"
    echo "      CC $src"
    clang "${CFLAGS[@]}" -c -o "$obj" "$src"
done

# --- 4. линковка ядра (ld.lld) ---
echo "[4/5] link kernel (ld.lld)"
ld.lld -m elf_i386 -T boot/linker.ld -o "$BUILD/kernel.bin" \
   "$BUILD"/kernel.o "$BUILD"/framebuffer.o "$BUILD"/display.o \
   "$BUILD"/font.o "$BUILD"/graphics.o

# --- 5. образ диска ---
echo "[5/5] os.img"
dd if=/dev/zero of=os.img bs=512 count=4096 status=none
dd if="$BUILD/boot.bin"   of=os.img bs=512 seek=0  conv=notrunc status=none
dd if="$BUILD/stage2.bin" of=os.img bs=512 seek=1  conv=notrunc status=none
dd if="$BUILD/kernel.bin" of=os.img bs=512 seek=33 conv=notrunc status=none

echo ""
echo "Готово: os.img ($(stat -c%s os.img 2>/dev/null || stat -f%z os.img) байт)"

if [ "${1:-}" = "run" ]; then
    echo "Запуск QEMU..."
    qemu-system-x86_64 -drive format=raw,file=os.img
fi