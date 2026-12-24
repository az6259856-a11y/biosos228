// bmp.c — потоковая отрисовка несжатых 24/32-bit BMP на VESA framebuffer.
#include <stdint.h>
#include "bmp.h"
#include "display.h"

extern void put_pixel(uint32_t x, uint32_t y, uint32_t color);

#define BMP_HEADER_MAX 64
#define BMP_ROW_MAX    4096

static uint8_t bmp_row[BMP_ROW_MAX];

static uint16_t rd16(const uint8_t* p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int bmp_show(struct fat32_fs* fs, const char* name)
{
    struct fat32_file file;
    uint8_t header[BMP_HEADER_MAX];
    if (fat32_open(fs, name, &file) != 0) return -1;
    int n = fat32_read(&file, header, sizeof(header));
    if (n < 54 || header[0] != 'B' || header[1] != 'M') return -1;

    uint32_t pixel_off = rd32(header + 10);
    uint32_t dib_size = rd32(header + 14);
    int32_t width_i = (int32_t)rd32(header + 18);
    int32_t height_i = (int32_t)rd32(header + 22);
    uint16_t planes = rd16(header + 26);
    uint16_t bpp = rd16(header + 28);
    uint32_t compression = rd32(header + 30);

    if (dib_size < 40 || planes != 1) return -1;
    if (bpp != 24 && bpp != 32) return -1;
    if (compression != 0) return -1; // BI_RGB only
    if (width_i <= 0 || height_i == 0) return -1;
    if (pixel_off < 54) return -1;

    uint32_t width = (uint32_t)width_i;
    uint32_t height = (uint32_t)(height_i < 0 ? -height_i : height_i);
    int top_down = height_i < 0;
    uint32_t bytes_pixel = bpp / 8u;
    uint32_t row_size = ((width * bytes_pixel + 3u) / 4u) * 4u;
    if (!row_size || row_size > BMP_ROW_MAX) return -1;
    if (width > 4096 || height > 4096) return -1;

    uint32_t sw = 0, sh = 0;
    display_size(&sw, &sh);
    if (!sw || !sh) return -1;

    uint32_t ox = (sw > width) ? (sw - width) / 2u : 0u;
    uint32_t oy = (sh > height) ? (sh - height) / 2u : 0u;
    clear_screen(0x00000000);

    // Reopen the file, skip headers and read pixels row by row.
    if (fat32_open(fs, name, &file) != 0) return -1;
    uint32_t skip = pixel_off;
    while (skip) {
        uint32_t chunk = skip > BMP_ROW_MAX ? BMP_ROW_MAX : skip;
        if (fat32_read(&file, bmp_row, chunk) != (int)chunk) return -1;
        skip -= chunk;
    }

    for (uint32_t row = 0; row < height; ++row) {
        if (fat32_read(&file, bmp_row, row_size) != (int)row_size) return -1;
        uint32_t image_y = top_down ? row : (height - 1u - row);
        uint32_t sy = oy + image_y;
        if (sy >= sh) continue;
        for (uint32_t x = 0; x < width; ++x) {
            uint32_t sx = ox + x;
            if (sx >= sw) continue;
            const uint8_t* p = bmp_row + x * bytes_pixel;
            uint32_t color = ((uint32_t)p[2] << 16) |
                             ((uint32_t)p[1] << 8) |
                             (uint32_t)p[0];
            put_pixel(sx, sy, color);
        }
    }

    display_set_colors(0x00FFFFFF, 0x00000000);
    display_home();
    return 0;
}
