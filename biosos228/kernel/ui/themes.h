// themes.h — цветовые схемы фона и текущий выбор
#pragma once
#include <stdint.h>

#define THEME_COUNT 5

struct theme {
    const char* name;
    uint32_t    bg;
};

extern const struct theme themes[THEME_COUNT];
extern uint32_t current_bg;      // текущий цвет фона (по умолчанию — themes[0].bg)

void themes_init(void);
int  themes_count(void);
const char* theme_name(int i);
uint32_t    theme_bg(int i);
void        theme_set(int i);
void        themes_set_color(uint32_t color);