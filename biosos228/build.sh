#!/usr/bin/env bash
# build.sh — сборка UltraZumerskayaOS (Linux/macOS)
# Использование:
#   ./build.sh [gcc|llvm] [run|clean]
#   TOOLCHAIN=gcc ./build.sh
# По умолчанию: gcc, если он доступен; иначе llvm.
set -euo pipefail
cd "$(dirname "$0")"

BUILD=build

# --- выбор тулчейна ---
TOOLCHAIN="${1:-${TOOLCHAIN:-}}"
if [ "$TOOLCHAIN" = "clean" ]; then
    rm -rf "$BUILD" os.img
    echo "Очищено: $BUILD, os.img"
    exit 0
fi
if [ -z "$TOOLCHAIN" ]; then
    if command -v gcc >/dev/null 2>&1 && command -v ld >/dev/null 2>&1; then
        TOOLCHAIN=gcc
    else
        TOOLCHAIN=llvm
    fi
fi
case "$TOOLCHAIN" in
    gcc|llvm) ;;
    *) echo "ОШИБКА: неизвестный тулчейн '$TOOLCHAIN' (ожидается gcc или llvm)"; exit 1 ;;
esac

echo "=== UltraZumerskayaOS build ($TOOLCHAIN) ==="

# --- проверка зависимостей ---
missing=0
tools=(nasm dd)
if [ "$TOOLCHAIN" = "gcc" ]; then
    tools+=(gcc ld objcopy)
else
    tools+=(clang ld.lld)
fi
for tool in "${tools[@]}"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "ОШИБКА: не найден '$tool'"
        missing=1
    fi
done
if [ "$missing" -eq 1 ]; then
    echo "Установи недостающее, например:"
    echo "  Debian/Ubuntu: sudo apt install nasm qemu-system-x86   # + gcc или clang lld"
    echo "  Fedora:        sudo dnf install nasm qemu-system-x86"
    echo "  Arch:          sudo pacman -S nasm qemu-system-x86"
    exit 1
fi

if [ "$TOOLCHAIN" = "llvm" ]; then
    # Проверка, что clang умеет i386-elf
    if ! echo 'int main(void){return 0;}' \
         | clang --target=i386-elf -ffreestanding -c -x c - -o /tmp/uzos_llvm_test.o 2>/dev/null; then
        echo "ОШИБКА: clang не поддерживает --target=i386-elf"
        rm -f /tmp/uzos_llvm_test.o
        exit 1
    fi
    rm -f /tmp/uzos_llvm_test.o
else
    # Проверка, что gcc собирает 32-битные объекты
    if ! echo 'int main(void){return 0;}' \
         | gcc -m32 -ffreestanding -c -x c - -o /tmp/uzos_gcc_test.o 2>/dev/null; then
        echo "ОШИБКА: gcc не может собирать 32-бит (-m32)."
        echo "Debian/Ubuntu: sudo apt install gcc-multilib"
        echo "Fedora:        sudo dnf install glibc-devel.i686"
        rm -f /tmp/uzos_gcc_test.o
        exit 1
    fi
    rm -f /tmp/uzos_gcc_test.o
fi

mkdir -p "$BUILD"

# --- списки исходников ---
CSOURCES=(
    kernel/kernel.c kernel/idt.c kernel/pit.c kernel/keyboard.c kernel/ata.c
    kernel/fat32.c kernel/menu.c kernel/settings.c kernel/shell.c kernel/themes.c
    kernel/vga_text.c
    graphics/framebuffer.c graphics/display.c graphics/font.c graphics/graphics.c
)

# --- флаги компиляции ---
if [ "$TOOLCHAIN" = "llvm" ]; then
    CC=(clang --target=i386-elf -march=i386)
    CFLAGS=(-ffreestanding -nostdlib
           -fno-stack-protector -fno-pic -fno-pie
           -mno-sse -mno-sse2 -mno-mmx -mno-80387
           -fno-asynchronous-unwind-tables
           -O2 -Wall -Wextra -I.)
    LINKER_LD="boot/linker_lld.ld"     # без OUTPUT_FORMAT(binary) — его не понимает lld
else
    CC=(gcc -m32)
    CFLAGS=(-ffreestanding -nostdlib -fno-pic -fno-pie -fno-stack-protector
           -march=i386 -mtune=i386 -mregparm=3 -fomit-frame-pointer
           -fno-asynchronous-unwind-tables
           -O2 -Wall -Wextra -I.)
    LINKER_LD="boot/linker.ld"
fi

# --- 1. boot sector ---
echo "[1/5] boot sector"
nasm -f bin -o "$BUILD/boot.bin" boot/boot.asm

# --- 2. stage2 ---
echo "[2/5] stage2"
nasm -f bin -I boot/stage2/ -I graphics/ \
     -o "$BUILD/stage2.bin" boot/stage2/stage2.asm

# --- 3. ядро (объекты) ---
echo "[3/5] kernel objects ($TOOLCHAIN)"
OBJS=()
for src in "${CSOURCES[@]}"; do
    obj="$BUILD/$(basename "${src%.c}").o"
    echo "      CC $src"
    "${CC[@]}" "${CFLAGS[@]}" -c -o "$obj" "$src"
    OBJS+=("$obj")
done
echo "      AS kernel/idt_asm.asm"
nasm -f elf32 -o "$BUILD/idt_asm.o" kernel/idt_asm.asm
OBJS+=("$BUILD/idt_asm.o")

# --- 4. линковка ядра ---
if [ "$TOOLCHAIN" = "llvm" ]; then
    echo "[4/5] link kernel (ld.lld)"
    ld.lld -m elf_i386 --oformat binary -T "$LINKER_LD" -o "$BUILD/kernel.bin" "${OBJS[@]}"
else
    echo "[4/5] link kernel (GNU ld)"
    ld -m elf_i386 --oformat elf32-i386 -T "$LINKER_LD" -o "$BUILD/kernel.elf" "${OBJS[@]}"
    objcopy -O binary --gap-fill 0 "$BUILD/kernel.elf" "$BUILD/kernel.bin"
    rm -f "$BUILD/kernel.elf"
fi

# размер ядра не должен превышать отведённое место (128 секторов = 64 КБ)
KSIZE=$(stat -c%s "$BUILD/kernel.bin" 2>/dev/null || stat -f%z "$BUILD/kernel.bin")
if [ "$KSIZE" -gt $((128*512)) ]; then
    echo "ОШИБКА: kernel.bin слишком большой: $KSIZE байт (максимум $((128*512)))"
    exit 1
fi

# --- 5. образ диска ---
echo "[5/5] os.img"
dd if=/dev/zero of=os.img bs=512 count=4096 status=none
dd if="$BUILD/boot.bin"   of=os.img bs=512 seek=0  conv=notrunc status=none
dd if="$BUILD/stage2.bin" of=os.img bs=512 seek=1  conv=notrunc status=none
dd if="$BUILD/kernel.bin" of=os.img bs=512 seek=33 conv=notrunc status=none

echo ""
echo "Готово: os.img ($(stat -c%s os.img 2>/dev/null || stat -f%z os.img) байт), ядро $KSIZE байт"

RUN="${2:-${1:-}}"
if [ "$RUN" = "run" ]; then
    echo "Запуск QEMU..."
    qemu-system-x86_64 -drive format=raw,file=os.img
fi
