#include <stdint.h>
#include "shell.h"
#include "fat32.h"
#include "themes.h"
#include "keyboard.h"
#include "display.h"
#include "ppm.h"
#include "ata.h"
#include "usb.h"

extern struct fat32_fs g_fs[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern uint8_t g_fs_kind[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern uint8_t g_fs_index[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern uint32_t g_fs_part_lba[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern int g_fs_count;
extern int g_fs_current;

static void print_dec(uint32_t v)
{
    char d[11];
    int n = 0;
    do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) display_putchar(d[--n]);
}

static void print_hex16(uint32_t v)
{
    const char* h = "0123456789ABCDEF";
    for (int i = 12; i >= 0; i -= 4) display_putchar(h[(v >> i) & 0xF]);
}

static const char* hc_type_name(uint8_t t)
{
    return t == 1 ? "UHCI" : t == 2 ? "OHCI" : t == 3 ? "EHCI" : "????";
}

static void cmd_usbinfo(void)
{
    display_write("USB HC=");
    print_dec(usb_hc_count());
    display_write(" LUN=");
    print_dec(usb_lun_count());
    display_putchar('\n');
    for (uint32_t i = 0; i < usb_hc_count(); ++i) {
        display_write("HC");
        print_dec(i);
        display_putchar(' ');
        display_write(hc_type_name(usb_hc_type(i)));
        display_write(" ports=");
        print_dec(usb_hc_port_count(i));
        display_write(" devs=");
        print_dec(usb_hc_device_count(i));
        display_putchar('\n');
        for (uint8_t p = 0; p < usb_hc_port_count(i); ++p) {
            display_write("  p");
            print_dec(p);
            display_write("=0x");
            print_hex16(usb_hc_port_status(i, p));
            display_putchar('\n');
        }
    }
    for (uint32_t i = 0; i < usb_lun_count(); ++i) {
        display_write(usb_lun_name(i));
        display_write(" sectors=");
        print_dec(usb_lun_sectors(i));
        display_putchar('\n');
    }
}

static const char* volume_name(int i)
{
    return g_fs_kind[i] ? usb_lun_name(g_fs_index[i])
                        : ata_device_name(g_fs_index[i]);
}

static struct fat32_fs* current_fs(void)
{
    if (g_fs_count <= 0 || g_fs_current < 0 || g_fs_current >= g_fs_count)
        return 0;
    return &g_fs[g_fs_current];
}

static void cmd_drives(void)
{
    if (!g_fs_count) {
        display_write("No mounted FAT32 volumes.\n");
        return;
    }
    for (int i = 0; i < g_fs_count; ++i) {
        display_write(i == g_fs_current ? "* " : "  ");
        display_putchar((char)('0' + i));
        display_write(": ");
        display_write(volume_name(i));
        display_write(" FAT32 LBA=");
        // Print the partition offset in decimal without libc.
        char digits[11];
        int n = 0;
        uint32_t value = g_fs_part_lba[i];
        do { digits[n++] = (char)('0' + value % 10); value /= 10; } while (value);
        while (n) display_putchar(digits[--n]);
        display_putchar('\n');
    }
}

static void cmd_use(int argc, char** argv)
{
    if (argc != 2 || argv[1][0] < '0' || argv[1][0] > '3' || argv[1][1]) {
        display_write("usage: use <volume-number>\n");
        return;
    }
    int index = argv[1][0] - '0';
    if (index >= g_fs_count) {
        display_write("volume not mounted; run drives\n");
        return;
    }
    g_fs_current = index;
    display_write("Active volume: ");
    display_write(volume_name(index));
    display_putchar('\n');
}

static int parse(char* line, char** argv, int max)
{
    int argc = 0;
    while (*line && argc < max) {
        while (*line == ' ') line++;
        if (!*line) break;
        argv[argc++] = line;
        while (*line && *line != ' ') line++;
        if (*line) *line++ = 0;
    }
    return argc;
}

static int str_eq(const char* a, const char* b)
{
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == 0 && *b == 0;
}

static void cmd_create(int argc, char** argv)
{
    struct fat32_fs* fs = current_fs();
    if (!fs) { display_write("No active FAT32 volume; run drives.\n"); return; }
    if (argc < 3) { display_write("usage: create <name> <text...>\n"); return; }
    char content[512];
    int n = 0;
    for (int i = 2; i < argc && n < 500; i++) {
        for (char* p = argv[i]; *p && n < 500; p++) content[n++] = *p;
        if (i + 1 < argc) content[n++] = ' ';
    }
    if (fat32_create_file(fs, argv[1], content, n) == 0)
        display_write("OK\n");
    else
        display_write("ERR\n");
}

static void cmd_read(int argc, char** argv)
{
    struct fat32_fs* fs = current_fs();
    if (!fs) { display_write("No active FAT32 volume; run drives.\n"); return; }
    if (argc < 2) { display_write("usage: read <name>\n"); return; }
    static char buf[2048];
    int n = fat32_read_file(fs, argv[1], buf, sizeof(buf) - 1);
    if (n < 0) { display_write("not found\n"); return; }
    buf[n] = 0;
    display_write(buf);
    display_putchar('\n');
}

static void cmd_show(int argc, char** argv)
{
    struct fat32_fs* fs = current_fs();
    if (!fs) { display_write("No active FAT32 volume; run drives.\n"); return; }
    if (argc != 2) { display_write("usage: show <image.ppm>\n"); return; }
    if (ppm_show(fs, argv[1]) != 0)
        display_write("not a supported P5/P6 image (maxval 255)\n");
}

static void cmd_ls(void)
{
    struct fat32_fs* fs = current_fs();
    if (!fs) { display_write("No active FAT32 volume; run drives.\n"); return; }
    static char names[32][12];
    uint32_t sizes[32];
    int n = fat32_list(fs, names, 32, sizes);
    if (n < 0) { display_write("disk read error\n"); return; }
    if (n == 0) { display_write("(empty)\n"); return; }
    for (int i = 0; i < n; i++) {
        display_write(names[i]);
        display_write("\n");
    }
}

void shell_run(void)
{
    char line[256];
    clear_screen(current_bg);
    display_set_colors(0x00FFFFFF, current_bg);
    display_home();
    display_write("Shell: drives use usbinfo read create show ls exit\n");
    display_write("show <file.ppm> — P5/P6 image, maxval 255\n\n");

    while (1) {
        display_write("> ");
        int len = 0;
        for (;;) {
            char c = keyboard_getchar();
            if (c == '\n') { display_putchar('\n'); break; }
            if (c == '\b') {
                if (len > 0) { len--; display_putchar('\b'); display_putchar(' '); display_putchar('\b'); }
                continue;
            }
            if (len < 250) { line[len++] = c; display_putchar(c); }
        }
        line[len] = 0;

        char* argv[16];
        int argc = parse(line, argv, 16);
        if (argc == 0) continue;
        if (str_eq(argv[0], "exit")) return;
        if (str_eq(argv[0], "drives")) { cmd_drives(); continue; }
        if (str_eq(argv[0], "usbinfo")) { cmd_usbinfo(); continue; }
        if (str_eq(argv[0], "use"))    { cmd_use(argc, argv); continue; }
        if (str_eq(argv[0], "ls"))     { cmd_ls(); continue; }
        if (str_eq(argv[0], "create")) { cmd_create(argc, argv); continue; }
        if (str_eq(argv[0], "read"))   { cmd_read(argc, argv); continue; }
        if (str_eq(argv[0], "show"))   { cmd_show(argc, argv); continue; }
        display_write("unknown command\n");
    }
}