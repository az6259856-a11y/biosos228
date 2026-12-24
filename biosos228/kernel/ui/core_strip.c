#include <stdint.h>
#include "core_strip.h"
#include "cpu.h"
#include "core_icon.h"
#include "display.h"
#include "boot_config.h"

extern void put_pixel(uint32_t x, uint32_t y, uint32_t color);

void core_strip_draw(void)
{
#if !CFG_CPUSHOW
    return;
#endif
    uint32_t width = 0, height = 0;
    display_size(&width, &height);
    if (width < 4 || height < 4) return;

    uint32_t count = cpu_core_count();
    if (!count) count = 1;
    if (count > width / 4u) count = width / 4u;

    uint32_t icon = CORE_ICON_SIZE;
    uint32_t gap = 6;
    uint32_t total = count * icon + (count > 1 ? (count - 1) * gap : 0);
    if (total > width) {
        icon = width / count;
        if (icon > CORE_ICON_SIZE) icon = CORE_ICON_SIZE;
        gap = (count > 1 && count * icon < width)
              ? (width - count * icon) / (count - 1) : 0;
        if (gap > 6) gap = 6;
        total = count * icon + (count > 1 ? (count - 1) * gap : 0);
    }

    uint32_t x0 = (width - total) / 2;
    uint32_t y0 = (height > icon + 4) ? height - icon - 4 : 0;
    for (uint32_t core = 0; core < count; ++core) {
        uint32_t ox = x0 + core * (icon + gap);
        for (uint32_t y = 0; y < icon; ++y) {
            uint32_t sy = (y * CORE_ICON_SIZE) / icon;
            for (uint32_t x = 0; x < icon; ++x) {
                uint32_t sx = (x * CORE_ICON_SIZE) / icon;
                uint32_t color = core_icon_pixels[sy * CORE_ICON_SIZE + sx];
                put_pixel(ox + x, y0 + y, color);
            }
        }
    }
}
