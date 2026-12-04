#include <stdint.h>

static uint32_t* framebuffer;
static uint32_t screen_width;
static uint32_t screen_height;
static uint32_t pitch;

void framebuffer_init(
    uint32_t* address,
    uint32_t width,
    uint32_t height,
    uint32_t pixels_per_line
) {
    framebuffer = address;
    screen_width = width;
    screen_height = height;
    pitch = pixels_per_line;
}

void put_pixel(uint32_t x, uint32_t y, uint32_t color) {
    if (x >= screen_width || y >= screen_height)
        return;

    uint32_t* pixel = (uint32_t*)
        ((uint8_t*)framebuffer + y * pitch + x * 4);

    *pixel = color;
}

void clear_screen(uint32_t color) {
    for (uint32_t y = 0; y < screen_height; y++) {
        for (uint32_t x = 0; x < screen_width; x++) {
            put_pixel(x, y, color);
        }
    }
}