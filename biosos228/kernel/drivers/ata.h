#pragma once
#include <stdint.h>
#include "blockdev.h"

#define ATA_MAX_DEVICES 4

void ata_init(void);
uint32_t ata_device_count(void);
blockdev_t* ata_blockdev(uint32_t index); // dense index среди обнаруженных ATA HDD
const char* ata_device_name(uint32_t index);

// Совместимость с прежним кодом: primary master.
int  ata_read (uint32_t lba, uint8_t count, void* buf);
int  ata_write(uint32_t lba, uint8_t count, const void* buf);
