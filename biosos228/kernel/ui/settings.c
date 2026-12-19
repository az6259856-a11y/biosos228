#include <stdint.h>
#include "settings.h"
#include "themes.h"
#include "keyboard.h"
#include "display.h"

void settings_run(void)
{
    int sel = 0;
    while (1) {
        display_set_colors(0x00FFFFFF, current_bg);
        clear_screen(current_bg);
        display_home();

        display_write("\n  SETTINGS — Background\n\n");
        int n = themes_count();
        for (int i = 0; i < n; i++) {
            display_write(i == sel ? "  > " : "    ");
            display_write(theme_name(i));
            display_write("\n");
        }
        display_write("\n  [Up/Down] choose  [Enter] apply  [Esc] back");

        char c = keyboard_getchar();
        if (c == (char)KEY_UP)         sel = (sel + n - 1) % n;
        else if (c == (char)KEY_DOWN)  sel = (sel + 1) % n;
        else if (c == '\n')           { theme_set(sel); return; }
        else if (c == (char)KEY_ESC)   return;
    }
}