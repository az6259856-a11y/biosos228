echo " Создаем пустой файл на 50 МБ..."
fallocate -l 50M uefi_disk.img

echo "💾 Форматируем его в FAT32..."
mkfs.fat -F 32 uefi_disk.img

echo "📂 Монтируем образ..."
sudo mount -o loop uefi_disk.img /mnt

echo "📁 Создаем структуру и копируем ПРАВИЛЬНЫЙ myapp.efi..."
sudo mkdir -p /mnt/EFI/BOOT
sudo cp myapp.efi /mnt/EFI/BOOT/BOOTX64.EFI

echo " Синхронизируем и отмонтируем..."
sync
sudo umount /mnt

echo "✅ Готово! Образ uefi_disk.img успешно создан."
file uefi_disk.img
