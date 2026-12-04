ARCH = x86_64
TARGET = myapp.efi
ELF_TARGET = $(TARGET:.efi=.so)

EFIINC = /usr/include/efi
EFIINCS = -I$(EFIINC) -I$(EFIINC)/$(ARCH) -I$(EFIINC)/protocol
EFILIB_PATH = /usr/lib
EFI_CRT_OBJS = /usr/lib/crt0-efi-$(ARCH).o

CFLAGS = $(EFIINCS) \
    -fno-stack-protector \
    -fpic \
    -fshort-wchar \
    -mno-red-zone \
    -ffreestanding \
    -fno-strict-aliasing \
    -Wall

LDFLAGS = \
    -nostdlib \
    -znocombreloc \
    -T /usr/lib/elf_$(ARCH)_efi.lds \
    -shared \
    -Bsymbolic \
    -L$(EFILIB_PATH) \
    $(EFI_CRT_OBJS)

all: $(TARGET)

# Шаг 1: Линковка в ELF-библиотеку (.so)
$(ELF_TARGET): main.o
	ld $(LDFLAGS) $^ -o $@ -lgnuefi -lefi
	@echo "Формат $(ELF_TARGET):"
	@file $@

# Шаг 2: Конвертация ELF в PE32+ (.efi)
$(TARGET): $(ELF_TARGET)
	objcopy \
	    -j .text \
	    -j .sdata \
	    -j .data \
	    -j .rodata \
	    -j .dynamic \
	    -j .dynsym \
	    -j .rel \
	    -j .rela \
	    -j .rel.* \
	    -j .rela.* \
	    -j .reloc \
	    --output-target=pe-x86-64 \
	    --subsystem=10 \
	    $^ $@
	@echo "EFI-приложение успешно создано: $@"

# Шаг 3: Компиляция C-кода
main.o: main.c
	gcc $(CFLAGS) -c $< -o $@

clean:
	rm -f main.o $(ELF_TARGET) $(TARGET)

.PHONY: all clean
