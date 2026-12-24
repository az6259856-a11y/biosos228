#include <stdint.h>
#include "idt.h"
#include "pit.h"
#include "keyboard.h"
#include "menu.h"
#include "settings.h"
#include "shell.h"
#include "themes.h"
#include "fat32.h"
#include "vga_text.h"
#include "ata.h"
#include "usb.h"
#include "display.h"
#include "boot_config.h"

#define FS_MAX (ATA_MAX_DEVICES + USB_MAX_LUNS)

extern uint8_t __bss_start[];
extern uint8_t __bss_end[];

struct boot_info {
    uint16_t width;
    uint16_t height;
    uint32_t framebuffer;
    uint32_t pitch;
    uint16_t bpp;
    uint16_t memmap_count;
    uint8_t  boot_drive;
    uint8_t  reserved;
    uint32_t kernel_lba;
} __attribute__((packed));

volatile struct boot_info* boot_info = (volatile struct boot_info*)0x6000;

struct fat32_fs g_fs[FS_MAX];
uint8_t g_fs_kind[FS_MAX];       // 0 = ATA, 1 = USB
uint8_t g_fs_index[FS_MAX];
uint32_t g_fs_part_lba[FS_MAX];
uint8_t g_dev_kind[FS_MAX];      // все обнаруженные блочные устройства
uint8_t g_dev_index[FS_MAX];
int g_dev_count;
int g_fs_count;
int g_fs_current;

static void clear_bss(void)
{
    for (uint8_t* p = __bss_start; p < __bss_end; p++) *p = 0;
}

void kernel_main(void)
{
    clear_bss();

    uint32_t fb   = boot_info->framebuffer;
    uint32_t w    = boot_info->width;
    uint32_t h    = boot_info->height;
    uint32_t p    = boot_info->pitch;
    uint32_t bpp  = boot_info->bpp;
    uint32_t need = (bpp == 16) ? 2 : (bpp == 24) ? 3 :
                    (bpp == 32) ? 4 : 0;

    // Проверяем не только bpp, но и остальные поля: если VBE вернул
    // мусор, лучше уйти в VGA-текст, чем писать в произвольную память.
    int video_ok = (need != 0) && fb >= 0x100000 &&
                   w >= 320 && w <= 4096 &&
                   h >= 200 && h <= 2160 &&
                   p >= w * need && p <= 32768;

    // VESA не удался → VGA text fallback
    if (!video_ok) {
        vga_init();
        vga_write("UltraZumerskayaOS (VGA text fallback)\n");
        vga_write("VESA unavailable. memmap entries: ");
        vga_put_uint(boot_info->memmap_count);
        vga_write("\nHalted.\n");
        for (;;) __asm__ volatile("hlt");
    }

    // Настройки из boot.txt (применены при сборке).
    themes_init();
    if (CFG_START_COLOR) themes_set_color(CFG_START_COLOR);
    display_set_scale(CFG_TEXT_SCALE);
    display_set_colors(0x00FFFFFF, current_bg);

    // Инициализация железа
    display_init((uint32_t*)boot_info->framebuffer,
                 boot_info->width, boot_info->height, boot_info->pitch,
                 boot_info->bpp);
    display_write("UltraZumerskayaOS\nVideo OK\n");
    idt_init();          // IDT: исключения CPU + IRQ0 (прерывания позже)
    pit_init();
    keyboard_init();
    ata_init();
    usb_init();

    // Присваиваем стабильные номера обнаруженным дискам: сначала ATA,
    // затем USB LUN. Shell-команда use d1/d2/... монтирует устройство.
    g_dev_count = 0;
    uint32_t ata_count = ata_device_count();
    for (uint32_t i = 0; i < ata_count && g_dev_count < FS_MAX; ++i) {
        g_dev_kind[g_dev_count] = 0;
        g_dev_index[g_dev_count++] = (uint8_t)i;
    }
    uint32_t usb_count = usb_lun_count();
    for (uint32_t i = 0; i < usb_count && g_dev_count < FS_MAX; ++i) {
        g_dev_kind[g_dev_count] = 1;
        g_dev_index[g_dev_count++] = (uint8_t)i;
    }

    // Для удобства пытаемся сразу смонтировать подходящие FAT32 тома.
    // use dN также может смонтировать диск позже, если boot-time scan не удался.
    g_fs_count = 0;
    g_fs_current = 0;
    display_write("Scanning disks...\n");
    for (uint32_t i = 0; i < ata_count && g_fs_count < FS_MAX; ++i) {
        blockdev_t* dev = ata_blockdev(i);
        uint32_t part_lba = 0;
        if (dev && fat32_mount_disk(&g_fs[g_fs_count], dev, &part_lba) == 0) {
            g_fs_kind[g_fs_count] = 0;
            g_fs_index[g_fs_count] = (uint8_t)i;
            g_fs_part_lba[g_fs_count] = part_lba;
            display_write("FAT32 mounted: ");
            display_write(ata_device_name(i));
            display_write("\n");
            ++g_fs_count;
        }
    }
    display_write("USB LUNs: ");
    vga_put_uint(usb_count);
    display_write("\n");
    for (uint32_t i = 0; i < usb_count && g_fs_count < FS_MAX; ++i) {
        blockdev_t* dev = usb_blockdev(i);
        uint32_t part_lba = 0;
        if (dev && fat32_mount_disk(&g_fs[g_fs_count], dev, &part_lba) == 0) {
            g_fs_kind[g_fs_count] = 1;
            g_fs_index[g_fs_count] = (uint8_t)i;
            g_fs_part_lba[g_fs_count] = part_lba;
            display_write("FAT32 mounted: ");
            display_write(usb_lun_name(i));
            display_write("\n");
            ++g_fs_count;
        } else {
            display_write("No FAT32 on ");
            display_write(usb_lun_name(i));
            display_write("\n");
        }
    }
    if (!g_fs_count) display_write("No FAT32 volume found\n");

    // Всё инициализировано — можно принимать прерывания.
    __asm__ volatile("sti");

    // Главный цикл
    while (1) {
        int choice = menu_run();
        if (choice == 0) {
            shell_run();
        } else if (choice == 1) {
            settings_run();
        } else {
            // Poweroff: ACPI или просто hlt
            for (;;) __asm__ volatile("hlt");
        }
    }
}