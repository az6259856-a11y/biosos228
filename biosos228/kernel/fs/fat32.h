// fat32.h
#pragma once
#include <stdint.h>
#include "blockdev.h"

struct fat32_fs {
    blockdev_t* dev;           // устройство, на котором живёт раздел
    uint32_t part_lba;         // начало раздела
    uint32_t fat_lba;          // LBA первой FAT (абсолютный)
    uint32_t data_lba;         // LBA области данных (абсолютный)
    uint32_t root_cluster;
    uint32_t sectors_per_cluster;
    uint32_t total_clusters;
    uint32_t sectors_per_fat;
    uint32_t total_sectors;
    uint8_t fat_count;
    uint8_t mounted;
};

int  fat32_mount(struct fat32_fs* fs, blockdev_t* dev, uint32_t part_lba);
// Ищет FAT32 на MBR-разделах диска, superfloppy и тестовом offset LBA 2048.
int  fat32_mount_disk(struct fat32_fs* fs, blockdev_t* dev, uint32_t* part_lba);
int  fat32_list(struct fat32_fs* fs, char names[][12], int max, uint32_t* sizes);
int  fat32_read_file(struct fat32_fs* fs, const char* name, void* buf, uint32_t max);
// Чтение куска файла с заданного смещения (для потоковой отрисовки).
int  fat32_read_file_at(struct fat32_fs* fs, const char* name,
                        uint32_t offset, void* buf, uint32_t max);

// Потоковое чтение: каталог и цепочка FAT проходятся один раз.
struct fat32_file {
    struct fat32_fs* fs;
    uint32_t cluster;
    uint32_t sector;
    uint32_t sector_byte;
    uint32_t remaining;
    uint32_t walked;
};
int  fat32_open(struct fat32_fs* fs, const char* name, struct fat32_file* file);
int  fat32_read(struct fat32_file* file, void* buf, uint32_t max);
int  fat32_create_file(struct fat32_fs* fs, const char* name, const void* buf, uint32_t len);
