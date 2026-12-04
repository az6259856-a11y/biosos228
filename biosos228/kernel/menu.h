// menu.h — главное меню ОС
#pragma once

// Возвращает: 0 = Start OS, 1 = Settings, 2 = Poweroff
int  menu_run(void);

// Показать баннер "VESA MODE OK" на 5 секунд (вызывается из kernel.c до меню)
void menu_show_boot_banner(void);