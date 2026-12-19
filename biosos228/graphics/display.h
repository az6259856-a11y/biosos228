// display.h — интерфейс текстового вывода поверх framebuffer.
//
// Это граница модуля graphics: UI и shell знают только эти функции
// и ничего не знают о VESA, pitch или формате пикселей.
#pragma once
#include <stdint.h>

// Инициализация по данным VBE из boot_info.
void display_init(uint32_t* fb, uint32_t width, uint32_t height,
                  uint32_t pitch_bytes, uint32_t bits_per_pixel);

void display_write(const char* s);
void display_putchar(char c);
void display_set_colors(uint32_t fg, uint32_t bg);
void display_home(void);
void display_show_cursor(void);

// Из framebuffer.c: залить весь экран цветом.
void clear_screen(uint32_t color);

// Текущие размеры экрана в пикселях.
void display_size(uint32_t* width, uint32_t* height);
