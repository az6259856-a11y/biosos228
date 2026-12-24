#include <stdint.h>
#include "shell.h"
#include "fat32.h"
#include "themes.h"
#include "keyboard.h"
#include "display.h"
#include "bmp.h"
#include "avi.h"
#include "ppm.h"
#include "ata.h"
#include "usb.h"
#include "boot_config.h"

extern struct fat32_fs g_fs[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern uint8_t g_fs_kind[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern uint8_t g_fs_index[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern uint32_t g_fs_part_lba[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern uint8_t g_dev_kind[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern uint8_t g_dev_index[ATA_MAX_DEVICES + USB_MAX_LUNS];
extern int g_dev_count;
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

static int mounted_volume(int kind, uint8_t device_index)
{
    for (int i = 0; i < g_fs_count; ++i)
        if (g_fs_kind[i] == kind && g_fs_index[i] == device_index) return i;
    return -1;
}

static blockdev_t* block_device(int kind, uint8_t index)
{
    return kind ? usb_blockdev(index) : ata_blockdev(index);
}

static const char* block_device_name(int kind, uint8_t index)
{
    return kind ? usb_lun_name(index) : ata_device_name(index);
}

static void cmd_drives(void)
{
    if (!g_dev_count) {
        display_write("No disks detected.\n");
        return;
    }
    for (int i = 0; i < g_dev_count; ++i) {
        int volume = mounted_volume(g_dev_kind[i], g_dev_index[i]);
        display_write(volume == g_fs_current ? "* " : "  ");
        display_putchar('d');
        print_dec((uint32_t)i + 1);
        display_write(": ");
        display_write(block_device_name(g_dev_kind[i], g_dev_index[i]));
        if (volume >= 0) {
            display_write(" FAT32 LBA=");
            print_dec(g_fs_part_lba[volume]);
            display_write(" (mounted)");
        } else {
            display_write(" (not mounted)");
        }
        display_putchar('\n');
    }
}

static int str_eq(const char* a, const char* b);

static void cmd_help(int argc, char** argv)
{
    if (argc == 1) {
        display_write("Commands:\n");
        display_write("  help [command] - this help / command details\n");
        display_write("  drives         - list physical disks d1,d2,...\n");
        display_write("  mount          - mount first unmounted FAT32 disk\n");
        display_write("  mount all      - mount every detected FAT32 disk\n");
        display_write("  mount dN       - mount and select physical disk dN\n");
        display_write("  use dN         - same as mount dN\n");
        display_write("  show <file>   - draw PPM/BMP picture\n");
        display_write("  play <file>   - play uncompressed AVI (ESC stops)\n");
        display_write("  ls / read / create / usbinfo / exit\n");
        return;
    }
    const char* c = argv[1];
    if (str_eq(c, "mount") || str_eq(c, "use")) {
        display_write("mount / use — mount or select a disk/volume\n");
        display_write("  1) run: drives\n");
        display_write("     example: d1: USB0 (not mounted)\n");
        display_write("  2) run: mount d1     (or: use d1)\n");
        display_write("  3) after 'Mounted ...' run: ls\n");
        display_write("mount        - mount the first unmounted FAT32 disk\n");
        display_write("mount all    - mount all detected FAT32 disks\n");
        display_write("use 0        - select volume number 0 from 'drives'\n");
    } else if (str_eq(c, "drives")) {
        display_write("drives — show detected physical disks\n");
        display_write("  d1,d2,... are stable device numbers; 'mount dN' uses them.\n");
        display_write("  '(mounted)' means its FAT32 volume is ready for ls/read/show.\n");
    } else if (str_eq(c, "show")) {
        display_write("show <file> — draw a picture on screen\n");
        display_write("  PPM: P5 grayscale or P6 RGB (maxval 255)\n");
        display_write("  BMP: uncompressed 24/32-bit BI_RGB\n");
        display_write("  AVI: also plays if filename ends in .AVI\n");
        display_write("  File must be on the active FAT32 volume (mount dN first).\n");
    } else if (str_eq(c, "play")) {
        display_write("play <file.avi> — play an AVI video\n");
        display_write("  Supported: uncompressed BI_RGB 24/32-bit video.\n");
        display_write("  Create with: ffmpeg -i in.mp4 -c:v rawvideo -pix_fmt bgr24 out.avi\n");
        display_write("  Press ESC to stop playback.\n");
    } else if (str_eq(c, "ls") || str_eq(c, "dir")) {
        display_write("ls (alias: dir) — list files on the active FAT32 volume\n");
    } else if (str_eq(c, "read") || str_eq(c, "cat")) {
        display_write("read (alias: cat) <file> — print a text file\n");
    } else if (str_eq(c, "create")) {
        display_write("create <name> <text> — write a text file (8.3 names)\n");
    } else if (str_eq(c, "usbinfo")) {
        display_write("usbinfo — list USB controllers, ports, LUNs and sector counts\n");
    } else if (str_eq(c, "exit")) {
        display_write("exit — return to the main menu\n");
    } else {
        display_write("unknown command; run help for the list\n");
    }
}

static int parse_disk_number(const char* arg, uint32_t* number)
{
    if (!arg || (arg[0] != 'd' && arg[0] != 'D') || !arg[1]) return 0;
    uint32_t value = 0;
    for (int i = 1; arg[i]; ++i) {
        if (arg[i] < '0' || arg[i] > '9') return 0;
        value = value * 10u + (uint32_t)(arg[i] - '0');
        if (value > (uint32_t)g_dev_count) return 0;
    }
    if (!value) return 0;
    *number = value;
    return 1;
}

// Returns volume index on success or -1. Quiet mode suppresses messages.
static int mount_disk_number(uint32_t number, int quiet)
{
    if (!number || number > (uint32_t)g_dev_count) {
        if (!quiet) {
            display_write("disk number out of range; run drives\n");
        }
        return -1;
    }
    int device = (int)number - 1;
    int volume = mounted_volume(g_dev_kind[device], g_dev_index[device]);
    if (volume < 0) {
        if (g_fs_count >= ATA_MAX_DEVICES + USB_MAX_LUNS) {
            if (!quiet) display_write("mount table full\n");
            return -1;
        }
        blockdev_t* dev = block_device(g_dev_kind[device], g_dev_index[device]);
        uint32_t part_lba = 0;
        if (!dev || fat32_mount_disk(&g_fs[g_fs_count], dev, &part_lba) != 0) {
            if (!quiet) {
                display_write("no supported FAT32 volume on d");
                print_dec(number);
                display_putchar('\n');
            }
            return -1;
        }
        volume = g_fs_count++;
        g_fs_kind[volume] = g_dev_kind[device];
        g_fs_index[volume] = g_dev_index[device];
        g_fs_part_lba[volume] = part_lba;
        if (!quiet) {
            display_write("Mounted ");
            display_write(block_device_name(g_dev_kind[device], g_dev_index[device]));
            display_write(" FAT32 at LBA ");
            print_dec(part_lba);
            display_putchar('\n');
        }
    }
    g_fs_current = volume;
    if (!quiet) {
        display_write("Active volume: ");
        display_write(volume_name(volume));
        display_putchar('\n');
    }
    return volume;
}

static void cmd_use(int argc, char** argv)
{
    if (argc != 2) {
        display_write("usage: use d<number> (mount/select disk)\n");
        display_write("   or: use <volume-number> (select mounted volume)\n");
        return;
    }
    uint32_t number = 0;
    if (parse_disk_number(argv[1], &number)) {
        mount_disk_number(number, 0);
        return;
    }
    if (argv[1][0] < '0' || argv[1][0] > '9' || argv[1][1]) {
        display_write("usage: use d<number> or use <volume-number>\n");
        return;
    }
    int volume = argv[1][0] - '0';
    if (volume >= g_fs_count) {
        display_write("volume not mounted; run drives or use d<number>\n");
        return;
    }
    g_fs_current = volume;
    display_write("Active volume: ");
    display_write(volume_name(volume));
    display_putchar('\n');
}

static void cmd_mount(int argc, char** argv)
{
    if (argc == 1) {
        for (int i = 0; i < g_dev_count; ++i) {
            if (mounted_volume(g_dev_kind[i], g_dev_index[i]) >= 0) continue;
            if (mount_disk_number((uint32_t)i + 1, 1) >= 0) {
                mount_disk_number((uint32_t)i + 1, 0);
                return;
            }
        }
        if (g_fs_count > 0) {
            g_fs_current = 0;
            display_write("Already mounted. Active volume: ");
            display_write(volume_name(0));
            display_putchar('\n');
        } else {
            display_write("No FAT32 volume. Run drives, then mount dN\n");
        }
        return;
    }
    if (str_eq(argv[1], "all")) {
        int mounted = 0, first = -1;
        for (int i = 0; i < g_dev_count; ++i) {
            int volume = mount_disk_number((uint32_t)i + 1, 1);
            if (volume >= 0) {
                ++mounted;
                if (first < 0) first = volume;
            }
        }
        if (first >= 0) g_fs_current = first;
        print_dec((uint32_t)mounted);
        display_write(" volume(s) mounted\n");
        return;
    }
    uint32_t number = 0;
    if (parse_disk_number(argv[1], &number)) {
        mount_disk_number(number, 0);
        return;
    }
    display_write("usage: mount / mount all / mount dN\n");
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
    if (!fs) { display_write("No active FAT32 volume; run mount or mount dN.\n"); return; }
    if (argc != 2) { display_write("usage: show <file.ppm|file.bmp|file.avi>\n"); return; }
    if (ppm_show(fs, argv[1]) == 0) return;
    if (bmp_show(fs, argv[1]) == 0) return;
    if (avi_play(fs, argv[1]) == 0) return;
    display_write("not a supported PPM/BMP/AVI file\n");
}

static void cmd_play(int argc, char** argv)
{
    struct fat32_fs* fs = current_fs();
    if (!fs) { display_write("No active FAT32 volume; run mount or mount dN.\n"); return; }
    if (argc != 2) { display_write("usage: play <file.avi>\n"); return; }
    if (avi_play(fs, argv[1]) != 0)
        display_write("not a supported uncompressed AVI (BI_RGB 24/32-bit)\n");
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
#if CFG_HINTS
    display_write("Shell: help drives mount use ls read create show play exit\n");
    display_write("help play  - AVI video, help mount - mount disks\n");
#endif
    display_write("Active volume: ");
    if (current_fs()) display_write(volume_name(g_fs_current));
    else display_write("(none; run mount)");
    display_write("\n\n");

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
        if (str_eq(argv[0], "help"))   { cmd_help(argc, argv); continue; }
        if (str_eq(argv[0], "drives")) { cmd_drives(); continue; }
        if (str_eq(argv[0], "usbinfo")) { cmd_usbinfo(); continue; }
        if (str_eq(argv[0], "use"))    { cmd_use(argc, argv); continue; }
        if (str_eq(argv[0], "mount"))  { cmd_mount(argc, argv); continue; }
        if (str_eq(argv[0], "ls") || str_eq(argv[0], "dir"))   { cmd_ls(); continue; }
        if (str_eq(argv[0], "create")) { cmd_create(argc, argv); continue; }
        if (str_eq(argv[0], "read") || str_eq(argv[0], "cat")) { cmd_read(argc, argv); continue; }
        if (str_eq(argv[0], "show"))   { cmd_show(argc, argv); continue; }
        if (str_eq(argv[0], "play"))   { cmd_play(argc, argv); continue; }
        display_write("unknown command\n");
    }
}