// pit.h — таймер PIT (100 Hz)
#pragma once
#include <stdint.h>

void     pit_init(void);
void     pit_handler(void);        // вызывается из IRQ0
void     sleep_ms(uint32_t ms);
uint32_t get_ticks(void);