#include <stdint.h>
#include "ata.h"

#define ATA_DATA   0x1F0
#define ATA_SECCNT 0x1F2
#define ATA_LBA0   0x1F3
#define ATA_LBA1   0x1F4
#define ATA_LBA2   0x1F5
#define ATA_DRIVE  0x1F6
#define ATA_STATUS 0x1F7
#define ATA_CMD    0x1F7
#define ATA_CTRL   0x3F6

static void outb(uint16_t p, uint8_t v){ __asm__ volatile("outb %0,%1" :: "a"(v), "Nd"(p)); }
static uint8_t inb(uint16_t p){ uint8_t v; __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static void outw(uint16_t p, uint16_t v){ __asm__ volatile("outw %0,%1" :: "a"(v), "Nd"(p)); }
static uint16_t inw(uint16_t p){ uint16_t v; __asm__ volatile("inw %1,%0" : "=a"(v) : "Nd"(p)); return v; }

static void ata_wait(void)
{
    while (inb(ATA_STATUS) & 0x80) ;               // BSY
    while (!(inb(ATA_STATUS) & 0x08) &&            // DRQ
            !(inb(ATA_STATUS) & 0x01)) ;           // ERR
}

void ata_init(void)
{
    outb(ATA_CTRL, 0x04);
    outb(ATA_CTRL, 0x00);
}

int ata_read(uint32_t lba, uint8_t count, void* buf)
{
    uint16_t* p = (uint16_t*)buf;
    outb(ATA_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));
    outb(ATA_SECCNT, count);
    outb(ATA_LBA0, lba & 0xFF);
    outb(ATA_LBA1, (lba >> 8) & 0xFF);
    outb(ATA_LBA2, (lba >> 16) & 0xFF);
    outb(ATA_CMD, 0x20);                            // READ SECTORS
    for (int s = 0; s < count; s++) {
        ata_wait();
        for (int i = 0; i < 256; i++) *p++ = inw(ATA_DATA);
    }
    return 0;
}

int ata_write(uint32_t lba, uint8_t count, const void* buf)
{
    const uint16_t* p = (const uint16_t*)buf;
    outb(ATA_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));
    outb(ATA_SECCNT, count);
    outb(ATA_LBA0, lba & 0xFF);
    outb(ATA_LBA1, (lba >> 8) & 0xFF);
    outb(ATA_LBA2, (lba >> 16) & 0xFF);
    outb(ATA_CMD, 0x30);                            // WRITE SECTORS
    for (int s = 0; s < count; s++) {
        ata_wait();
        for (int i = 0; i < 256; i++) outw(ATA_DATA, *p++);
    }
    outb(ATA_CMD, 0xE7);                            // FLUSH CACHE
    ata_wait();
    return 0;
}