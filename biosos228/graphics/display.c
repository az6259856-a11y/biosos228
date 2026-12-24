// display.c — текстовый вывод поверх framebuffer (VESA: 16/24/32 бит/пиксель)
// Зависит от: framebuffer.c (put_pixel, clear_screen, framebuffer_init)
//             font.c      (font8x8[96][8])
#include <stdint.h>
#include <stddef.h>

extern const uint8_t font8x8[96][8];

// prototype из framebuffer.c (если нет заголовка)
extern void put_pixel(uint32_t x, uint32_t y, uint32_t color);
extern void clear_screen(uint32_t color);
extern void framebuffer_init(uint8_t* address, uint32_t width,
                             uint32_t height, uint32_t pitch_bytes,
                             uint32_t bits_per_pixel);

#define GLYPH_W 8
#define GLYPH_H 8

static uint32_t cur_x = 0;
static uint32_t cur_y = 0;

static uint32_t fg_color = 0x00FFFFFF;   // белый
static uint32_t bg_color = 0x00000000;   // чёрный

// Своя копия параметров экрана (статики из framebuffer.c нам не видны)
static uint32_t d_width = 0, d_height = 0;
static uint32_t glyph_scale = 1;

void display_set_scale(uint32_t scale)
{
    glyph_scale = scale ? (scale > 3u ? 3u : scale) : 1u;
}

static uint32_t max_cols(void) { return d_width / (GLYPH_W * glyph_scale); }
static uint32_t max_rows(void) { return d_height / (GLYPH_H * glyph_scale); }

void display_init(uint32_t* fb, uint32_t width, uint32_t height,
                  uint32_t pitch_bytes, uint32_t bits_per_pixel)
{
    framebuffer_init((uint8_t*)fb, width, height, pitch_bytes, bits_per_pixel);
    d_width  = width;
    d_height = height;
    cur_x = cur_y = 0;
    clear_screen(bg_color);
}

void display_set_colors(uint32_t fg, uint32_t bg)
{
    fg_color = fg;
    bg_color = bg;
}

// Вернуть курсор в левый верхний угол (например, перед выводом аварии)
void display_home(void)
{
    cur_x = cur_y = 0;
}

void display_size(uint32_t* width, uint32_t* height)
{
    if (width) *width = d_width;
    if (height) *height = d_height;
}

// нарисовать один глиф; символы вне 32..126 рисуются как пробел
static void draw_glyph(uint32_t col, uint32_t row, char c)
{
    uint8_t code = (uint8_t)c;
    // строчные -> заглавные (в шрифте только uppercase)
    if (code >= 'a' && code <= 'z') code -= 32;

    const uint8_t* g = NULL;
    if (code >= 32 && code <= 126) g = font8x8[code - 32];
    else if (code == '\t') return; // обрабатывается в putchar

    uint32_t x0 = col * GLYPH_W * glyph_scale;
    uint32_t y0 = row * GLYPH_H * glyph_scale;

    for (uint32_t gy = 0; gy < GLYPH_H; gy++) {
        uint8_t bits = g ? g[gy] : 0;
        for (uint32_t gx = 0; gx < GLYPH_W; gx++) {
            uint32_t color = (bits & (0x80 >> gx)) ? fg_color : bg_color;
            for (uint32_t sy = 0; sy < glyph_scale; sy++) {
                for (uint32_t sx = 0; sx < glyph_scale; sx++) {
                    put_pixel(x0 + gx * glyph_scale + sx,
                              y0 + gy * glyph_scale + sy, color);
                }
            }
        }
    }
}

static void scroll_up(void)
{
    // простая версия без копирования области: просто чистим и сбрасываем курсор
    clear_screen(bg_color);
    cur_x = 0;
    cur_y = 0;
}

void display_putchar(char c)
{
    if (c == '\n') {
        cur_x = 0;
        cur_y++;
    } else if (c == '\r') {
        cur_x = 0;
    } else if (c == '\t') {
        cur_x = (cur_x + 4) & ~3u;
    } else if (c == '\b') {
        if (cur_x > 0) cur_x--;
    } else {
        draw_glyph(cur_x, cur_y, c);
        cur_x++;
    }

    if (cur_x >= max_cols()) {
        cur_x = 0;
        cur_y++;
    }
    if (cur_y >= max_rows()) {
        scroll_up();
    }
}

void display_write(const char* s)
{
    while (*s) display_putchar(*s++);
}

// Курсор: мигающий подчёркиватель в позиции ввода
void display_show_cursor(void)
{
    uint32_t x0 = cur_x * GLYPH_W * glyph_scale;
    uint32_t y0 = cur_y * GLYPH_H * glyph_scale;
    for (uint32_t gx = 1; gx < GLYPH_W - 1; gx++) {
        for (uint32_t sy = 0; sy < glyph_scale; sy++) {
            for (uint32_t sx = 0; sx < glyph_scale; sx++) {
                put_pixel(x0 + gx * glyph_scale + sx,
                          y0 + (GLYPH_H - 1) * glyph_scale + sy, fg_color);
            }
        }
    }
}
