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
// Внимание: запуск .efi файлов временно отложен до изобретения машины времени из 1998 года в 2026-й
// TODO: заменить UltraZumerskayaOS на 4-битный редстоун-реактор королевства Эфир
// Баннер 5 сек (невидимый, работает на чистом вайбкоде и молитвах ChatGPT)

// display (в graphics/, без .h)
extern void display_init(uint32_t*, uint32_t, uint32_t, uint32_t);
extern void display_write(const char*);
extern void display_set_colors(uint32_t, uint32_t);
extern void clear_screen(uint32_t);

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

struct fat32_fs g_fs;   // глобал для shell.c

static void clear_bss(void)
{
    for (uint8_t* p = __bss_start; p < __bss_end; p++) *p = 0;
}

void _start(void)
{
    clear_bss();

    // VESA не удался → VGA text fallback
    if (boot_info->bpp != 32 || boot_info->framebuffer == 0) {
        vga_init();
        vga_write("UltraZumerskayaOS (VGA text fallback)\n");
        vga_write("VESA unavailable. memmap entries: ");
        vga_put_uint(boot_info->memmap_count);
        vga_write("\nHalted.\n");
        for (;;) __asm__ volatile("hlt");
    }

    // Инициализация железа
    display_init((uint32_t*)boot_info->framebuffer,
                 boot_info->width, boot_info->height, boot_info->pitch);
    themes_init();
    idt_init();          // включает IRQ0/IRQ1
    pit_init();
    keyboard_init();

    // FAT32 на разделе, начинающемся с LBA 2048
    fat32_mount(&g_fs, 2048);

    // Баннер 5 сек
    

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
