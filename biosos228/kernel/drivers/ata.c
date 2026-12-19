#include <stdint.h>
#include "ata.h"

#define ATA_MAX_DEVICES 4
#define ATA_STATUS      7
#define ATA_COMMAND     7
#define ATA_ALT_STATUS  0
#define ATA_CONTROL     0
#define ATA_DATA        0
#define ATA_ERR         0x01
#define ATA_DRQ         0x08
#define ATA_DF          0x20
#define ATA_BSY         0x80
#define ATA_TIMEOUT     1000000u

struct ide_channel {
    uint16_t io;
    uint16_t control;
};

struct ata_device {
    blockdev_t block;
    struct ide_channel* channel;
    uint8_t slave;
    uint8_t lba48;
    const char* name;
};

static struct ide_channel channels[2] = {
    { 0x1F0, 0x3F6 },
    { 0x170, 0x376 },
};
static struct ata_device devices[ATA_MAX_DEVICES];
static uint32_t device_count;

static void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0,%1" :: "a"(value), "Nd"(port));
}

static uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1,%0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outw(uint16_t port, uint16_t value)
{
    __asm__ volatile("outw %0,%1" :: "a"(value), "Nd"(port));
}

static uint16_t inw(uint16_t port)
{
    uint16_t value;
    __asm__ volatile("inw %1,%0" : "=a"(value) : "Nd"(port));
    return value;
}

static void ata_delay(struct ata_device* dev)
{
    (void)inb(dev->channel->control);
    (void)inb(dev->channel->control);
    (void)inb(dev->channel->control);
    (void)inb(dev->channel->control);
}

// Wait until BSY clears. When require_drq is set, also wait for DRQ.
static int ata_wait(struct ata_device* dev, int require_drq)
{
    uint16_t status_port = dev->channel->io + ATA_STATUS;
    for (uint32_t i = 0; i < ATA_TIMEOUT; ++i) {
        uint8_t status = inb(status_port);
        if (status == 0x00 || status == 0xFF) return -1;
        if (status & ATA_BSY) continue;
        if (status & (ATA_ERR | ATA_DF)) return -1;
        if (!require_drq || (status & ATA_DRQ)) return 0;
    }
    return -1;
}

static void ata_select(struct ata_device* dev, uint8_t lba_mode, uint32_t lba)
{
    uint8_t drive = (uint8_t)(0xA0 | (dev->slave << 4));
    if (lba_mode) {
        drive = (uint8_t)(0xE0 | (dev->slave << 4) | ((lba >> 24) & 0x0F));
    }
    outb(dev->channel->io + 6, drive);
    ata_delay(dev);
}

static int ata_identify(struct ata_device* dev)
{
    uint16_t id[256];
    uint16_t io = dev->channel->io;

    ata_select(dev, 0, 0);
    outb(io + 2, 0);
    outb(io + 3, 0);
    outb(io + 4, 0);
    outb(io + 5, 0);
    outb(io + ATA_COMMAND, 0xEC); // IDENTIFY DEVICE

    uint8_t status = inb(io + ATA_STATUS);
    if (status == 0 || status == 0xFF) return -1;
    if (ata_wait(dev, 0) != 0) return -1;

    // Nonzero LBA mid/high usually means an ATAPI device, not an ATA disk.
    if (inb(io + 4) != 0 || inb(io + 5) != 0) return -1;
    if (ata_wait(dev, 1) != 0) return -1;
    for (int i = 0; i < 256; ++i) id[i] = inw(io + ATA_DATA);

    if ((id[0] & 0x8000) || !(id[49] & (1u << 9))) return -1;

    uint32_t sectors28 = (uint32_t)id[60] | ((uint32_t)id[61] << 16);
    if (!sectors28) return -1;
    dev->lba48 = ((id[83] & 0xC000) == 0x4000) && (id[83] & (1u << 10));

    uint32_t sectors = sectors28;
    if (dev->lba48) {
        uint32_t low = (uint32_t)id[100] | ((uint32_t)id[101] << 16);
        uint32_t high = (uint32_t)id[102] | ((uint32_t)id[103] << 16);
        // Our filesystem layer uses 32-bit LBAs, so expose at most 2 TiB.
        if (high || low > sectors) sectors = (high || low > 0xFFFFFFFFu)
                                            ? 0xFFFFFFFFu : low;
    }
    dev->block.sectors = sectors;
    return 0;
}

static int ata_transfer(struct ata_device* dev, uint32_t lba, uint8_t count,
                        void* buffer, int write)
{
    if (!dev || !count || !buffer || !dev->block.sectors) return -1;
    if (lba >= dev->block.sectors || count > dev->block.sectors - lba) return -1;

    uint32_t last = lba + count - 1;
    int use_lba48 = last > 0x0FFFFFFFu;
    if (use_lba48 && !dev->lba48) return -1;

    uint16_t io = dev->channel->io;
    if (use_lba48) {
        outb(io + 6, (uint8_t)(0x40 | (dev->slave << 4)));
        ata_delay(dev);
        if (ata_wait(dev, 0) != 0) return -1;
        // For LBA48, high-order bytes are written before low-order bytes.
        outb(io + 2, 0);
        outb(io + 3, (uint8_t)(lba >> 24));
        outb(io + 4, 0);
        outb(io + 5, 0);
        outb(io + 2, count);
        outb(io + 3, (uint8_t)lba);
        outb(io + 4, (uint8_t)(lba >> 8));
        outb(io + 5, (uint8_t)(lba >> 16));
        outb(io + ATA_COMMAND, write ? 0x34 : 0x24);
    } else {
        ata_select(dev, 1, lba);
        if (ata_wait(dev, 0) != 0) return -1;
        outb(io + 2, count);
        outb(io + 3, (uint8_t)lba);
        outb(io + 4, (uint8_t)(lba >> 8));
        outb(io + 5, (uint8_t)(lba >> 16));
        outb(io + ATA_COMMAND, write ? 0x30 : 0x20);
    }

    uint16_t* words = (uint16_t*)buffer;
    for (uint32_t sector = 0; sector < count; ++sector) {
        if (ata_wait(dev, 1) != 0) return -1;
        if (write) {
            for (int i = 0; i < 256; ++i) outw(io + ATA_DATA, *words++);
        } else {
            for (int i = 0; i < 256; ++i) *words++ = inw(io + ATA_DATA);
        }
    }

    if (ata_wait(dev, 0) != 0) return -1;
    if (write) {
        outb(io + ATA_COMMAND, dev->lba48 ? 0xEA : 0xE7); // FLUSH CACHE
        if (ata_wait(dev, 0) != 0) return -1;
    }
    return 0;
}

static int bd_read(blockdev_t* block, uint32_t lba, uint8_t count, void* buf)
{
    return ata_transfer((struct ata_device*)block->context, lba, count, buf, 0);
}

static int bd_write(blockdev_t* block, uint32_t lba, uint8_t count, const void* buf)
{
    return ata_transfer((struct ata_device*)block->context, lba, count,
                        (void*)buf, 1);
}

void ata_init(void)
{
    static const char* names[ATA_MAX_DEVICES] = {
        "Primary Master", "Primary Slave", "Secondary Master", "Secondary Slave"
    };
    device_count = 0;
    for (uint32_t ch = 0; ch < 2; ++ch) {
        // Disable channel IRQs; the driver uses polling PIO.
        outb(channels[ch].control, 0x02);
        for (uint32_t slave = 0; slave < 2; ++slave) {
            struct ata_device* dev = &devices[ch * 2 + slave];
            dev->channel = &channels[ch];
            dev->slave = (uint8_t)slave;
            dev->lba48 = 0;
            dev->name = names[ch * 2 + slave];
            dev->block.read = bd_read;
            dev->block.write = bd_write;
            dev->block.sectors = 0;
            dev->block.context = dev;
            if (ata_identify(dev) == 0) ++device_count;
        }
    }
}

uint32_t ata_device_count(void)
{
    return device_count;
}

blockdev_t* ata_blockdev(uint32_t index)
{
    for (uint32_t slot = 0, found = 0; slot < ATA_MAX_DEVICES; ++slot) {
        if (!devices[slot].block.sectors) continue;
        if (found++ == index) return &devices[slot].block;
    }
    return 0;
}

const char* ata_device_name(uint32_t index)
{
    for (uint32_t slot = 0, found = 0; slot < ATA_MAX_DEVICES; ++slot) {
        if (!devices[slot].block.sectors) continue;
        if (found++ == index) return devices[slot].name;
    }
    return "Unknown";
}

// Legacy convenience wrappers: use the primary-master disk.
int ata_read(uint32_t lba, uint8_t count, void* buf)
{
    blockdev_t* dev = ata_blockdev(0);
    return dev ? dev->read(dev, lba, count, buf) : -1;
}

int ata_write(uint32_t lba, uint8_t count, const void* buf)
{
    blockdev_t* dev = ata_blockdev(0);
    return dev ? dev->write(dev, lba, count, buf) : -1;
}
