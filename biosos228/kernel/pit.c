#include <stdint.h>
#include "pit.h"

static volatile uint32_t ticks = 0;

void pit_init(void)
{
    uint32_t div = 1193180 / 100;   // 100 Hz
    __asm__ volatile("outb %%al, %%dx" :: "a"(0x36), "d"(0x43));
    __asm__ volatile("outb %%al, %%dx" :: "a"((uint8_t)(div & 0xFF)), "d"(0x40));
    __asm__ volatile("outb %%al, %%dx" :: "a"((uint8_t)(div >> 8)),   "d"(0x40));
}

void pit_handler(void) { ticks++; }

uint32_t get_ticks(void) { return ticks; }

void sleep_ms(uint32_t ms)
{
    uint32_t target = ticks + ms / 10;
    while (ticks < target)
        __asm__ volatile("hlt");
}