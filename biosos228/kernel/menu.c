#include <stdint.h>
#include "menu.h"
#include "themes.h"
#include "keyboard.h"
#include "pit.h"

// Из display.c (в graphics/, без .h — объявляем вручную)
extern void display_write(const char*);
extern void display_putchar(char);
extern void display_set_colors(uint32_t fg, uint32_t bg);
extern void clear_screen(uint32_t color);

// ------------------------------------------------------------
// Перерисовать экран текущим фоном
// ------------------------------------------------------------
static void theme_apply(void)
{
    display_set_colors(0x00FFFFFF, current_bg);
    clear_screen(current_bg);
}

// ------------------------------------------------------------
// Баннер "VESA MODE OK" на 5 секунд
// ------------------------------------------------------------


// ------------------------------------------------------------
// Главное меню
// ------------------------------------------------------------
static void draw_menu(int sel)
{
    theme_apply();
    display_write("\n\n");
    display_write("     ULTRAZUMERSKAYA OS\n\n");

    const char* items[3] = { "Start OS", "Settings", "Poweroff" };
    for (int i = 0; i < 3; i++) {
        display_write(i == sel ? "  > " : "    ");
        display_write(items[i]);
        display_write("\n");
    }
    display_write("\n     [Up/Down] choose  [Enter] select");
}

int menu_run(void)
{
    int sel = 0;
    while (1) {
        draw_menu(sel);
        char c = keyboard_getchar();

        if (c == (char)KEY_UP)         sel = (sel + 2) % 3;
        else if (c == (char)KEY_DOWN)  sel = (sel + 1) % 3;
        else if (c == '\n') {
            if (sel == 0) return 0;   // Start OS
            if (sel == 1) return 1;   // Settings
            if (sel == 2) return 2;   // Poweroff
        }
    }
}