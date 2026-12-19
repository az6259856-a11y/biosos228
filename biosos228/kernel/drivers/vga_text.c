// vga_text.c — прямой вывод в VGA text buffer 0xB8000 (80x25)
#include <stdint.h>
#include "vga_text.h"

#define VGA_TEXT ((volatile uint16_t*)0xB8000)
#define VGA_COLS 80
#define VGA_ROWS 25
#define VGA_ATTR 0x1F   // white on blue

static int vga_x = 0;
static int vga_y = 0;

static void vga_clear(void)
{
    for (int i = 0; i < VGA_COLS * VGA_ROWS; i++)
        VGA_TEXT[i] = (uint16_t)((VGA_ATTR << 8) | ' ');
    vga_x = 0;
    vga_y = 0;
}

void vga_init(void) { vga_clear(); }

void vga_putchar(char c)
{
    if (c == '\n') {
        vga_x = 0;
        vga_y++;
    } else if (c == '\r') {
        vga_x = 0;
    } else if (c == '\b') {
        if (vga_x > 0) vga_x--;
        VGA_TEXT[vga_y * VGA_COLS + vga_x] = (uint16_t)((VGA_ATTR << 8) | ' ');
        return;
    } else {
        VGA_TEXT[vga_y * VGA_COLS + vga_x] =
            (uint16_t)((VGA_ATTR << 8) | (uint8_t)c);
        vga_x++;
    }
    if (vga_x >= VGA_COLS) { vga_x = 0; vga_y++; }
    if (vga_y >= VGA_ROWS) vga_clear();
}

void vga_write(const char* s)
{
    while (*s) vga_putchar(*s++);
}

void vga_put_uint(uint32_t v)
{
    char buf[12];
    int i = 0;
    if (v == 0) { vga_putchar('0'); return; }
    while (v > 0 && i < 12) { buf[i++] = '0' + (v % 10); v /= 10; }
    while (i > 0) vga_putchar(buf[--i]);
}

void vga_put_hex(uint32_t v)
{
    static const char hx[] = "0123456789ABCDEF";
    vga_write("0x");
    for (int i = 28; i >= 0; i -= 4)
        vga_putchar(hx[(v >> i) & 0xF]);
}