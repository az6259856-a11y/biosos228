#!/usr/bin/env bash
set -Eeuo pipefail

APP="${1:-myapp.efi}"
OUT="${2:-uefi_disk.iso}"
WORK="uefi_iso_work"

if [[ ! -f "$APP" ]]; then
    echo "Ошибка: файл EFI не найден: $APP" >&2
    echo "Использование: $0 [myapp.efi] [uefi_disk.iso]" >&2
    exit 1
fi

for cmd in xorriso mtools; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "Ошибка: не найдена команда $cmd." >&2
        echo "Установи зависимости: sudo pacman -S xorriso mtools dosfstools" >&2
        exit 1
    fi
done

echo "📁 Подготавливаем каталог ISO..."
rm -rf -- "$WORK"
mkdir -p "$WORK/EFI/BOOT"

echo "📦 Копируем EFI-приложение..."
install -m 0644 "$APP" "$WORK/EFI/BOOT/BOOTX64.EFI"

echo "💿 Создаём FAT-образ для UEFI-загрузки..."
BOOTIMG="$WORK/efiboot.img"
truncate -s 4M "$BOOTIMG"
mkfs.fat -F 12 "$BOOTIMG" >/dev/null
mmd -i "$BOOTIMG" ::/EFI
mmd -i "$BOOTIMG" ::/EFI/BOOT
mcopy -i "$BOOTIMG" "$APP" ::/EFI/BOOT/BOOTX64.EFI

echo "🛠️ Собираем ISO с EFI El Torito boot image..."
xorriso -as mkisofs \
    -R -J \
    -V UEFI_APP \
    -e efiboot.img \
    -no-emul-boot \
    -o "$OUT" \
    "$WORK"

echo "🔎 Проверяем результат..."
file "$OUT"
echo "✅ Готово: $OUT"
echo "Подключи ISO в VirtualBox: Settings → Storage → Optical Drive."
echo "Убедись, что для виртуальной машины включён EFI."
