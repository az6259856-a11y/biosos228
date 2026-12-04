bits 32

global idt_load
global isr_irq0
global isr_irq1
extern pit_handler
extern keyboard_handler

section .text

idt_load:
    mov eax, [esp + 4]
    lidt [eax]
    ret

isr_irq0:
    pusha
    call pit_handler
    mov al, 0x20
    out 0x20, al
    popa
    iretd

isr_irq1:
    pusha
    call keyboard_handler
    mov al, 0x20
    out 0x20, al
    popa
    iretd