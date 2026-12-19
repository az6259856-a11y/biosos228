#include <stdint.h>

static uint8_t* framebuffer;
static uint32_t screen_width;
static uint32_t screen_height;
static uint32_t pitch;
static uint32_t bpp;

void framebuffer_init(
    uint8_t* address,
    uint32_t width,
    uint32_t height,
    uint32_t pitch_bytes,
    uint32_t bits_per_pixel
) {
    framebuffer = address;
    screen_width = width;
    screen_height = height;
    pitch = pitch_bytes;
    bpp = bits_per_pixel;
}

void put_pixel(uint32_t x, uint32_t y, uint32_t color) {
    if (!framebuffer || x >= screen_width || y >= screen_height)
        return;

    uint8_t* row = framebuffer + y * pitch;

    if (bpp == 32) {
        ((uint32_t*)row)[x] = color;
    } else if (bpp == 24) {
        uint8_t* p = row + x * 3;
        p[0] = (uint8_t)(color);        // B
        p[1] = (uint8_t)(color >> 8);   // G
        p[2] = (uint8_t)(color >> 16);  // R
    } else if (bpp == 16) {
        // 5-6-5
        uint16_t r = (uint16_t)((color >> 19) & 0x1F);
        uint16_t g = (uint16_t)((color >> 10) & 0x3F);
        uint16_t b = (uint16_t)((color >> 3) & 0x1F);
        ((uint16_t*)row)[x] = (uint16_t)((r << 11) | (g << 5) | b);
    }
}

void clear_screen(uint32_t color) {
    for (uint32_t y = 0; y < screen_height; y++) {
        for (uint32_t x = 0; x < screen_width; x++) {
            put_pixel(x, y, color);
        }
    }
}
