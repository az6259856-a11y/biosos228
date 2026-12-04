// fat32.h
#pragma once
#include <stdint.h>

struct fat32_fs {
    uint32_t part_lba;         // начало раздела
    uint32_t fat_lba;          // LBA первой FAT
    uint32_t data_lba;         // LBA области данных
    uint32_t root_cluster;
    uint32_t sectors_per_cluster;
    uint32_t total_clusters;
};

int  fat32_mount(struct fat32_fs* fs, uint32_t part_lba);
int  fat32_list(struct fat32_fs* fs, char names[][12], int max, uint32_t* sizes);
int  fat32_read_file(struct fat32_fs* fs, const char* name, void* buf, uint32_t max);
int  fat32_create_file(struct fat32_fs* fs, const char* name, const void* buf, uint32_t len);