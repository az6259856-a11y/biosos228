#include <stdint.h>
#include "idt.h"

struct idt_entry {
    uint16_t base_lo;
    uint16_t sel;
    uint8_t  always0;
    uint8_t  flags;
    uint16_t base_hi;
} __attribute__((packed));

struct idt_ptr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

static struct idt_entry idt[256];
static struct idt_ptr   idtp;

extern void idt_load(uint32_t);
extern void isr_irq0(void);
extern void isr_irq1(void);
extern void isr_irq7(void);
extern void isr_irq15(void);
extern void isr_irq_default(void);

// Таблица обработчиков исключений CPU (0..31), определена в idt_asm.asm
extern void* isr_stub_table[32];

static void idt_set(int n, uint32_t base, uint16_t sel, uint8_t flags)
{
    idt[n].base_lo = base & 0xFFFF;
    idt[n].base_hi = (base >> 16) & 0xFFFF;
    idt[n].sel     = sel;
    idt[n].always0 = 0;
    idt[n].flags   = flags;
}

static void outb(uint16_t p, uint8_t v){ __asm__ volatile("outb %0,%1" :: "a"(v), "Nd"(p)); }

static void pic_remap(void)
{
    outb(0x20, 0x11); outb(0xA0, 0x11);
    outb(0x21, 0x20); outb(0xA1, 0x28);
    outb(0x21, 0x04); outb(0xA1, 0x02);
    outb(0x21, 0x01); outb(0xA1, 0x01);
    outb(0x21, 0xFE);       // IRQ0 (таймер) разрешён, IRQ1 замаскирован:
                            // клавиатуру опрашиваем сами через порт 0x60
    outb(0xA1, 0xFF);
}

// ------------------------------------------------------------
// Печать исключения. Пишем сразу в двух местах:
//   - в VGA-текст 0xB8000 (видно, если графика ещё не включена);
//   - через display_write (видно в графическом режиме).
// ------------------------------------------------------------
#include "display.h"

static void vga_clear(void)
{
    volatile uint16_t* v = (volatile uint16_t*)0xB8000;
    for (int i = 0; i < 80 * 25; i++) v[i] = 0x0F20;
}

static void vga_putc(char c)
{
    static uint32_t pos = 0;
    volatile uint16_t* v = (volatile uint16_t*)0xB8000;
    if (c == '\n') {
        pos = (pos / 80 + 1) * 80;
    } else {
        v[pos] = (uint16_t)(uint8_t)c | 0x0F00;
        pos++;
    }
    if (pos >= 80 * 25) pos = 0;
}

static void vga_puts(const char* s)
{
    while (*s) vga_putc(*s++);
}

static char* u32hex(char* p, uint32_t v, int digits)
{
    const char* h = "0123456789ABCDEF";
    while (digits-- > 0) { *p++ = h[(v >> (digits * 4)) & 0xF]; }
    return p;
}

void exception_handler(uint32_t vec, uint32_t eip)
{
    __asm__ volatile("cli");

    char msg[96];
    char* p = msg;
    const char* a = "\n*** CPU EXCEPTION #";
    while (*a) *p++ = *a++;
    p = u32hex(p, vec, 2);
    const char* b = " at EIP 0x";
    while (*b) *p++ = *b++;
    p = u32hex(p, eip, 8);
    if (vec == 14) {
        uint32_t cr2;
        __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        const char* c = " CR2 0x";
        while (*c) *p++ = *c++;
        p = u32hex(p, cr2, 8);
    }
    const char* d = " ***\nSystem halted.\n";
    while (*d) *p++ = *d++;
    *p = 0;

    vga_clear();
    clear_screen(0x00000000);
    display_home();
    vga_puts(msg);
    display_write(msg);
    for (;;) __asm__ volatile("cli; hlt");
}

void idt_init(void)
{
    // Все исключения CPU: вместо тройного fault и ребута — сообщение.
    for (int i = 0; i < 32; i++)
        idt_set(i, (uint32_t)isr_stub_table[i], 0x08, 0x8E);

    // IRQ0 (таймер); клавиатуру (IRQ1) опрашиваем через порт 0x60,
    // потому что на многих системах с USB-клавиатурой IRQ1 не приходит.
    idt_set(0x20, (uint32_t)isr_irq0, 0x08, 0x8E);
    idt_set(0x21, (uint32_t)isr_irq1, 0x08, 0x8E);

    // Остальные IRQ замаскированы, но «ложные» (spurious) всё равно
    // могут прийти. Ставим заглушки, чтобы не было тройного fault.
    for (int i = 0x22; i <= 0x2F; i++) {
        if (i == 0x27)
            idt_set(i, (uint32_t)isr_irq7, 0x08, 0x8E);
        else if (i == 0x2F)
            idt_set(i, (uint32_t)isr_irq15, 0x08, 0x8E);
        else
            idt_set(i, (uint32_t)isr_irq_default, 0x08, 0x8E);
    }

    idtp.limit = sizeof(idt) - 1;
    idtp.base  = (uint32_t)&idt;

    pic_remap();
    idt_load((uint32_t)&idtp);
    // Прерывания включит kernel.c, когда всё уже инициализировано.
}
