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
    outb(0x21, 0xFC);       // IRQ0 (таймер) + IRQ1 (клавиатура)
    outb(0xA1, 0xFF);
}

void idt_init(void)
{
    idt_set(0x20, (uint32_t)isr_irq0, 0x08, 0x8E);
    idt_set(0x21, (uint32_t)isr_irq1, 0x08, 0x8E);

    idtp.limit = sizeof(idt) - 1;
    idtp.base  = (uint32_t)&idt;

    pic_remap();
    idt_load((uint32_t)&idtp);
    __asm__ volatile("sti");
}