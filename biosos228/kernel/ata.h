#pragma once
#include <stdint.h>
void ata_init(void);
int  ata_read (uint32_t lba, uint8_t count, void* buf);
int  ata_write(uint32_t lba, uint8_t count, const void* buf);