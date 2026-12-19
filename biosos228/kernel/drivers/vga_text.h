// vga_text.h — текстовый вывод в VGA 0xB8000 (fallback, когда VESA не удался)
#pragma once

void vga_init(void);
void vga_write(const char* s);
void vga_putchar(char c);
void vga_put_uint(uint32_t v);
void vga_put_hex(uint32_t v);