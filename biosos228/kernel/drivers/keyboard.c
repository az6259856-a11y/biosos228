// keyboard.c — PS/2 клавиатура, scancode set 1, обработка 0xE0-префикса
#include <stdint.h>
#include "keyboard.h"

#define KBUF 64

static volatile char kbuf[KBUF];
static volatile int  khead = 0, ktail = 0;
static volatile int  ext   = 0;   // ожидаем второй байт после 0xE0

static uint8_t inb(uint16_t p)
{
    uint8_t v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(p));
    return v;
}

// scancode set 1 -> ASCII (только основная часть, без Shift/Caps — упрощение)
static const char map[128] = {
    0,   KEY_ESC, '1','2','3','4','5','6','7','8','9','0','-','=', '\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,   'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,   '\\','z','x','c','v','b','n','m',',','.','/', 0,'*',
    0,   ' ', 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
    0,   0,   0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
    0,   0,   0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
    0,   0,   0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
};

static void kb_push(char c)
{
    int n = (khead + 1) % KBUF;
    if (n == ktail) return;          // буфер полон — теряем символ
    kbuf[khead] = c;
    khead = n;
}

void keyboard_init(void)
{
    khead = ktail = 0;
    ext = 0;
    // Сбрасываем состояние контроллера: дочитываем всё, что накопилось.
    // Ограничиваем цикл: на системах без i8042 статус может читаться
    // как 0xFF, иначе здесь был бы вечный цикл.
    for (int i = 0; i < 100000 && (inb(0x64) & 0x01); i++)
        (void)inb(0x60);
}

// Вызывается из IRQ1 (idt_asm.asm)
static void handle_scancode(uint8_t sc)
{
    if (sc == 0xE0) { ext = 1; return; }        // префикс extended
    if (sc & 0x80) { ext = 0; return; }         // break code — игнор

    char c = 0;
    if (ext) {
        ext = 0;
        switch (sc) {
            case 0x48: c = KEY_UP;    break;
            case 0x50: c = KEY_DOWN;  break;
            case 0x4B: c = KEY_LEFT;  break;
            case 0x4D: c = KEY_RIGHT; break;
            default:   c = 0;         break;
        }
    } else {
        c = map[sc & 0x7F];
    }
    if (c) kb_push(c);
}

void keyboard_handler(void)
{
    handle_scancode(inb(0x60));
}

// Забрать байты прямо из контроллера. Нужно на системах, где IRQ1
// не приходит (например, USB-клавиатура без PS/2-эмуляции).
static void kb_poll(void)
{
    for (int i = 0; i < 16 && (inb(0x64) & 0x01); i++)
        handle_scancode(inb(0x60));
}

int keyboard_tryget(void)
{
    if (ktail == khead) return -1;
    char c = kbuf[ktail];
    ktail = (ktail + 1) % KBUF;
    return (unsigned char)c;
}

char keyboard_getchar(void)
{
    // Намеренно без hlt: если таймер/IRQ1 не работают, CPU всё равно
    // продолжит опрашивать контроллер, а не «заснёт» навсегда.
    for (;;) {
        int c = keyboard_tryget();
        if (c >= 0) return (char)c;
        kb_poll();
    }
}