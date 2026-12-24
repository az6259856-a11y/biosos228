// themes.c — цветовые схемы фона
#include "themes.h"

const struct theme themes[THEME_COUNT] = {
    { "Black",       0x00000000 },
    { "Blue",        0x00101080 },
    { "Dark Green",  0x00104010 },
    { "Maroon",      0x00601010 },
    { "Purple",      0x00401050 },
};

uint32_t current_bg = 0x00000000;

void themes_init(void)            { current_bg = themes[0].bg; }
int  themes_count(void)           { return THEME_COUNT; }
const char* theme_name(int i)     { return (i >= 0 && i < THEME_COUNT) ? themes[i].name : ""; }
uint32_t    theme_bg(int i)       { return (i >= 0 && i < THEME_COUNT) ? themes[i].bg   : 0; }
void        theme_set(int i)      { if (i >= 0 && i < THEME_COUNT) current_bg = themes[i].bg; }
void        themes_set_color(uint32_t color) { current_bg = color; }