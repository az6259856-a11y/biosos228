// avi.c — потоковое воспроизведение AVI с несжатыми кадрами BI_RGB.
//
// Поддерживаются 24/32-bit BI_RGB, top-down и bottom-up DIB.
// Кадры читаются напрямую через fat32_file, без загрузки файла целиком.
#include <stdint.h>
#include "avi.h"
#include "display.h"
#include "pit.h"
#include "keyboard.h"

extern void put_pixel(uint32_t x, uint32_t y, uint32_t color);

#define AVI_IO_BUF 4096

struct avi_reader {
    struct fat32_file file;
    uint32_t pos;
    uint32_t size;
    uint8_t scratch[512];
};

struct avi_format {
    uint32_t width, height;
    uint16_t bpp;
    int top_down;
    uint32_t delay_ms;
    uint32_t row_size;
};

static uint16_t rd16(const uint8_t* p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int avi_read(struct avi_reader* r, uint8_t* buf, uint32_t len)
{
    if (len > r->size - r->pos) return 0;
    if (!len) return 1;
    if (fat32_read(&r->file, buf, len) != (int)len) return 0;
    r->pos += len;
    return 1;
}

static int avi_skip(struct avi_reader* r, uint32_t len)
{
    while (len) {
        uint32_t chunk = len > sizeof(r->scratch) ? sizeof(r->scratch) : len;
        if (!avi_read(r, r->scratch, chunk)) return 0;
        len -= chunk;
    }
    return 1;
}

static int parse_strl(struct avi_reader* r, uint32_t end, struct avi_format* fmt)
{
    uint8_t chunk[8];
    while (r->pos + 8 <= end) {
        if (!avi_read(r, chunk, 8)) return 0;
        uint32_t size = rd32(chunk + 4);
        uint32_t next = r->pos + size + (size & 1u);
        if (chunk[0] == 's' && chunk[1] == 't' &&
            chunk[2] == 'r' && chunk[3] == 'f' && size >= 40) {
            uint8_t dib[40];
            if (!avi_read(r, dib, 40)) return 0;
            uint32_t w = rd32(dib + 4);
            int32_t h = (int32_t)rd32(dib + 8);
            uint16_t bpp = rd16(dib + 14);
            uint32_t comp = rd32(dib + 16);
            uint16_t planes = rd16(dib + 12);
            if (planes != 1 || comp != 0 || (bpp != 24 && bpp != 32))
                return 0;
            if (!w || !h || w > 4096 || (uint32_t)(h < 0 ? -h : h) > 4096)
                return 0;
            fmt->width = w;
            fmt->height = (uint32_t)(h < 0 ? -h : h);
            fmt->top_down = h < 0;
            fmt->bpp = bpp;
            uint32_t row = ((w * (bpp / 8u) + 3u) / 4u) * 4u;
            if (!row || row > AVI_IO_BUF) return 0;
            fmt->row_size = row;
            return 1;
        }
        if (next > end) return 0;
        if (!avi_skip(r, next - r->pos)) return 0;
    }
    return fmt->width != 0;
}

static int parse_hdrl(struct avi_reader* r, uint32_t end, struct avi_format* fmt)
{
    uint8_t chunk[8];
    while (r->pos + 8 <= end) {
        if (!avi_read(r, chunk, 8)) return 0;
        uint32_t size = rd32(chunk + 4);
        uint32_t next = r->pos + size + (size & 1u);
        if (chunk[0] == 'a' && chunk[1] == 'v' &&
            chunk[2] == 'i' && chunk[3] == 'h' && size >= 4) {
            uint8_t avih[56];
            if (!avi_read(r, avih, size > 56 ? 56 : size)) return 0;
            uint32_t us = rd32(avih);
            uint32_t ms = us / 1000u;
            fmt->delay_ms = ms < 20 ? 20 : (ms > 500 ? 500 : ms);
        } else if (chunk[0] == 'L' && chunk[1] == 'I' &&
                   chunk[2] == 'S' && chunk[3] == 'T' && size >= 4) {
            uint8_t type[4];
            if (!avi_read(r, type, 4)) return 0;
            if (type[0] == 's' && type[1] == 't' &&
                type[2] == 'r' && type[3] == 'l') {
                if (!parse_strl(r, r->pos + size - 4, fmt)) return 0;
            } else if (!avi_skip(r, size - 4)) {
                return 0;
            }
        }
        if (next > end) return 0;
        if (!avi_skip(r, next - r->pos)) return 0;
    }
    return fmt->width != 0;
}

static int play_movi(struct avi_reader* r, uint32_t end,
                     const struct avi_format* fmt)
{
    static uint8_t row[AVI_IO_BUF];
    uint32_t sw = 0, sh = 0;
    display_size(&sw, &sh);
    if (!sw || !sh) return 0;

    uint32_t ox = (sw > fmt->width) ? (sw - fmt->width) / 2u : 0u;
    uint32_t oy = (sh > fmt->height) ? (sh - fmt->height) / 2u : 0u;
    uint32_t bytes_pixel = fmt->bpp / 8u;
    uint32_t frame_bytes = fmt->row_size * fmt->height;
    uint8_t chunk[8];
    uint32_t frames = 0;

    clear_screen(0x00000000);
    while (r->pos + 8 <= end) {
        if (!avi_read(r, chunk, 8)) return 0;
        uint32_t size = rd32(chunk + 4);
        uint32_t next = r->pos + size + (size & 1u);
        int is_frame = chunk[2] == 'd' &&
                       (chunk[3] == 'b' || chunk[3] == 'c');
        if (is_frame && size >= frame_bytes) {
            for (uint32_t fy = 0; fy < fmt->height; ++fy) {
                if (!avi_read(r, row, fmt->row_size)) return 0;
                uint32_t image_y = fmt->top_down ? fy : (fmt->height - 1u - fy);
                uint32_t sy = oy + image_y;
                if (sy >= sh) continue;
                for (uint32_t x = 0; x < fmt->width; ++x) {
                    uint32_t sx = ox + x;
                    if (sx >= sw) continue;
                    const uint8_t* p = row + x * bytes_pixel;
                    uint32_t color = ((uint32_t)p[2] << 16) |
                                     ((uint32_t)p[1] << 8) |
                                     (uint32_t)p[0];
                    put_pixel(sx, sy, color);
                }
            }
            ++frames;
            if (frames > 1 && fmt->delay_ms) sleep_ms(fmt->delay_ms);
            if (frames > 2 && keyboard_tryget() == (int)KEY_ESC) break;
        }
        if (next > end) return 0;
        if (!avi_skip(r, next - r->pos)) return 0;
    }
    display_set_colors(0x00FFFFFF, 0x00000000);
    display_home();
    return frames ? 1 : 0;
}

int avi_play(struct fat32_fs* fs, const char* name)
{
    struct avi_reader r;
    uint8_t header[12];
    struct avi_format fmt = { 0, 0, 0, 0, 0, 40 };
    fmt.delay_ms = 40;

    if (fat32_open(fs, name, &r.file) != 0) return -1;
    r.pos = 0;
    r.size = r.file.remaining;
    if (!avi_read(&r, header, 12)) return -1;
    if (header[0] != 'R' || header[1] != 'I' || header[2] != 'F' ||
        header[3] != 'F' || header[8] != 'A' || header[9] != 'V' ||
        header[10] != 'I' || header[11] != ' ') return -1;

    int played = 0;
    uint8_t chunk[8];
    while (r.pos + 8 <= r.size) {
        if (!avi_read(&r, chunk, 8)) break;
        uint32_t size = rd32(chunk + 4);
        uint32_t next = r.pos + size + (size & 1u);
        if (next > r.size) break;
        if (chunk[0] == 'L' && chunk[1] == 'I' &&
            chunk[2] == 'S' && chunk[3] == 'T' && size >= 4) {
            uint8_t type[4];
            if (!avi_read(&r, type, 4)) break;
            uint32_t list_end = r.pos + size - 4;
            if (type[0] == 'h' && type[1] == 'd' &&
                type[2] == 'r' && type[3] == 'l') {
                if (!parse_hdrl(&r, list_end, &fmt)) break;
            } else if (type[0] == 'm' && type[1] == 'o' &&
                       type[2] == 'v' && type[3] == 'i') {
                played = play_movi(&r, list_end, &fmt);
                break;
            } else if (!avi_skip(&r, list_end - r.pos)) {
                break;
            }
        }
        if (!avi_skip(&r, next - r.pos)) break;
    }
    return played ? 0 : -1;
}
