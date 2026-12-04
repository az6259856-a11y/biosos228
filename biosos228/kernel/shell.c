#include <stdint.h>
#include "shell.h"
#include "fat32.h"
#include "themes.h"
#include "keyboard.h"

extern void display_write(const char*);
extern void display_putchar(char);
extern void display_set_colors(uint32_t fg, uint32_t bg);
extern void clear_screen(uint32_t color);

extern struct fat32_fs g_fs;    // определён в kernel.c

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
    if (argc < 3) { display_write("usage: create <name> <text...>\n"); return; }
    char content[512];
    int n = 0;
    for (int i = 2; i < argc && n < 500; i++) {
        for (char* p = argv[i]; *p && n < 500; p++) content[n++] = *p;
        if (i + 1 < argc) content[n++] = ' ';
    }
    if (fat32_create_file(&g_fs, argv[1], content, n) == 0)
        display_write("OK\n");
    else
        display_write("ERR\n");
}

static void cmd_read(int argc, char** argv)
{
    if (argc < 2) { display_write("usage: read <name>\n"); return; }
    static char buf[2048];
    int n = fat32_read_file(&g_fs, argv[1], buf, sizeof(buf) - 1);
    if (n < 0) { display_write("not found\n"); return; }
    buf[n] = 0;
    display_write(buf);
    display_putchar('\n');
}

static void cmd_ls(void)
{
    static char names[32][12];
    uint32_t sizes[32];
    int n = fat32_list(&g_fs, names, 32, sizes);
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
    display_write("UltraZumerskayaOS shell. Commands: create, read, ls, exit\n\n");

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
        if (str_eq(argv[0], "ls"))     { cmd_ls(); continue; }
        if (str_eq(argv[0], "create")) { cmd_create(argc, argv); continue; }
        if (str_eq(argv[0], "read"))   { cmd_read(argc, argv); continue; }
        display_write("unknown command\n");
    }
}