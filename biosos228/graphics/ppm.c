// ppm.c — потоковая отрисовка PPM (P5/P6) на VESA framebuffer.
//
// Поддерживаются P5 (grayscale) и P6 (RGB) с maxval 255. Файл читается
// кусками по строке через fat32_read_file_at(), поэтому изображение
// большого размера не требует целого буфера в памяти.
#include <stdint.h>
#include "ppm.h"
#include "display.h"

extern void put_pixel(uint32_t x, uint32_t y, uint32_t color);

#define PPM_HEADER_MAX 128
#define PPM_ROW_MAX    4096

static uint8_t ppm_row[PPM_ROW_MAX];

static void skip_space(const uint8_t* p, int len, int* at)
{
    while (*at < len && (p[*at] == ' ' || p[*at] == '\t' ||
                         p[*at] == '\r' || p[*at] == '\n')) {
        ++*at;
    }
}

static void skip_comments(const uint8_t* p, int len, int* at)
{
    for (;;) {
        skip_space(p, len, at);
        if (*at < len && p[*at] == '#') {
            while (*at < len && p[*at] != '\n') ++*at;
            continue;
        }
        break;
    }
}

static int read_number(const uint8_t* p, int len, int* at, uint32_t* out)
{
    skip_comments(p, len, at);
    if (*at >= len || p[*at] < '0' || p[*at] > '9') return -1;
    uint32_t v = 0;
    while (*at < len && p[*at] >= '0' && p[*at] <= '9') {
        v = v * 10u + (uint32_t)(p[*at] - '0');
        ++*at;
    }
    *out = v;
    return 0;
}

static uint8_t scale255(uint32_t v, uint32_t maxval)
{
    if (maxval == 255) return (uint8_t)v;
    return (uint8_t)((v * 255u) / maxval);
}

int ppm_show(struct fat32_fs* fs, const char* name)
{
    struct fat32_file file;
    uint8_t header[PPM_HEADER_MAX];
    if (fat32_open(fs, name, &file) != 0) return -1;
    int n = fat32_read(&file, header, sizeof(header));
    if (n < 8 || header[0] != 'P' || (header[1] != '5' && header[1] != '6'))
        return -1;

    int at = 2;
    uint32_t width = 0, height = 0, maxval = 0;
    if (read_number(header, n, &at, &width) != 0 ||
        read_number(header, n, &at, &height) != 0 ||
        read_number(header, n, &at, &maxval) != 0) return -1;
    if (!width || !height || !maxval || maxval > 65535) return -1;
    if (width > 4096 || height > 4096) return -1;

    // After maxval exactly one whitespace character separates header and data.
    skip_space(header, n, &at);
    if (at >= n) return -1;
    uint32_t data_off = (uint32_t)at;
    uint32_t bytes_per_pixel = (header[1] == '6') ? 3u : 1u;
    uint32_t row_bytes = width * bytes_per_pixel;
    if (!row_bytes || row_bytes > PPM_ROW_MAX) return -1;

    uint32_t sw = 0, sh = 0;
    display_size(&sw, &sh);
    if (!sw || !sh) return -1;

    uint32_t ox = (sw > width) ? (sw - width) / 2u : 0u;
    uint32_t oy = (sh > height) ? (sh - height) / 2u : 0u;
    clear_screen(0x00000000);

    // Reopen and skip the header so rows are read sequentially.
    if (fat32_open(fs, name, &file) != 0) return -1;
    uint32_t skip = data_off;
    while (skip) {
        uint32_t chunk = skip > PPM_ROW_MAX ? PPM_ROW_MAX : skip;
        if (fat32_read(&file, ppm_row, chunk) != (int)chunk) return -1;
        skip -= chunk;
    }

    for (uint32_t y = 0; y < height; ++y) {
        if (fat32_read(&file, ppm_row, row_bytes) != (int)row_bytes) return -1;
        uint32_t sy = oy + y;
        if (sy >= sh) continue;
        for (uint32_t x = 0; x < width; ++x) {
            uint32_t sx = ox + x;
            if (sx >= sw) continue;
            uint32_t color;
            if (bytes_per_pixel == 3) {
                uint32_t i = x * 3u;
                color = ((uint32_t)scale255(ppm_row[i], maxval) << 16) |
                        ((uint32_t)scale255(ppm_row[i + 1], maxval) << 8) |
                        (uint32_t)scale255(ppm_row[i + 2], maxval);
            } else {
                uint8_t v = scale255(ppm_row[x], maxval);
                color = ((uint32_t)v << 16) | ((uint32_t)v << 8) | v;
            }
            put_pixel(sx, sy, color);
        }
    }
    display_set_colors(0x00FFFFFF, 0x00000000);
    display_home();
    return 0;
}
