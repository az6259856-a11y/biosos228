// keyboard.h — PS/2 клавиатура (scancode set 1)
#pragma once

// Специальные коды (не ASCII), возвращаемые keyboard_getchar
#define KEY_UP    0x80
#define KEY_DOWN  0x81
#define KEY_LEFT  0x82
#define KEY_RIGHT 0x83
#define KEY_ESC   0x1B

void keyboard_init(void);
int  keyboard_tryget(void);        // -1 если пусто, иначе код
char keyboard_getchar(void);       // блокирует до нажатия (опрос контроллера)