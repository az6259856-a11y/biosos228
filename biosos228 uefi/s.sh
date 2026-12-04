#!/bin/bash

echo "🔨 Компиляция main.c..."
gcc -I/usr/include/efi -I/usr/include/efi/x86_64 -I/usr/include/efi/protocol \
    -fno-stack-protector -fpic -fshort-wchar -mno-red-zone \
    -ffreestanding -fno-strict-aliasing -Wall \
    -c main.c -o main.o

if [ $? -ne 0 ]; then
    echo "❌ Ошибка компиляции!"
    exit 1
fi

echo "🔗 Линковка..."
ld -nostdlib -znocombreloc \
    -T /usr/lib/elf_x86_64_efi.lds \
    -shared -Bsymbolic \
    -L/usr/lib /usr/lib/crt0-efi-x86_64.o \
    main.o -o myapp.so -lgnuefi -lefi

if [ $? -ne 0 ]; then
    echo "❌ Ошибка линковки!"
    exit 1
fi

echo " Конвертация в EFI (PE32+)..."
objcopy -j .text -j .sdata -j .data -j .rodata \
    -j .dynamic -j .dynsym -j .rel -j .rela -j .rel.* -j .rela.* -j .reloc \
    --output-target=pei-x86-64 \
    --subsystem=10 \
    myapp.so myapp.efi

if [ $? -ne 0 ]; then
    echo "❌ Ошибка конвертации!"
    exit 1
fi

echo "✅ Проверка формата..."
file myapp.efi

echo "🎉 Готово! Файл myapp.efi создан."
