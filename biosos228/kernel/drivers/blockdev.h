// blockdev.h — интерфейс блочного устройства (драйвер диска).
//
// FAT32 и любой другой модуль ФС работают только с этой структурой
// и не знают, ATA это, USB или что-то ещё. Чтобы добавить новый
// драйвер, достаточно вернуть свой blockdev_t*.
#pragma once
#include <stdint.h>

typedef struct blockdev {
    // Возврат: 0 — успех, -1 — ошибка.
    int (*read)(struct blockdev* self, uint32_t lba,
                uint8_t count, void* buf);
    int (*write)(struct blockdev* self, uint32_t lba,
                 uint8_t count, const void* buf);
    uint32_t sectors;          // размер устройства в секторах (0 = неизвестно)
    void* context;              // приватные данные драйвера
} blockdev_t;
