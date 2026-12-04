// graphics.c — примитивы рисования поверх framebuffer
#include <stdint.h>
#include <stddef.h>

extern void put_pixel(uint32_t x, uint32_t y, uint32_t color);

void fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color)
{
    for (uint32_t dy = 0; dy < h; dy++)
        for (uint32_t dx = 0; dx < w; dx++)
            put_pixel(x + dx, y + dy, color);
}

void draw_hline(uint32_t x, uint32_t y, uint32_t len, uint32_t color)
{
    fill_rect(x, y, len, 1, color);
}

void draw_vline(uint32_t x, uint32_t y, uint32_t len, uint32_t color)
{
    fill_rect(x, y, 1, len, color);
}

// Брезенхем
void draw_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color)
{
    int32_t dx = (x1 > x0) ? x1 - x0 : x0 - x1;
    int32_t sx = (x0 < x1) ? 1 : -1;
    int32_t dy = (y1 > y0) ? y0 - y1 : y1 - y0;
    int32_t sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;

    for (;;) {
        put_pixel((uint32_t)x0, (uint32_t)y0, color);
        if (x0 == x1 && y0 == y1) break;
        int32_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void draw_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color)
{
    draw_hline(x, y, w, color);
    draw_hline(x, y + h - 1, w, color);
    draw_vline(x, y, h, color);
    draw_vline(x + w - 1, y, h, color);
}

// RGB -> 0x00RRGGBB
uint32_t rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}
