bits 32

global idt_load
global isr_irq0
global isr_irq1
global isr_stub_table
global isr_irq7
global isr_irq15
global isr_irq_default
extern pit_handler
extern keyboard_handler
extern exception_handler

section .text

idt_load:
    mov eax, [esp + 4]
    lidt [eax]
    ret

; ------------------------------------------------------------
; Обработчики исключений CPU (0..31).
; Раньше в IDT были только IRQ0/IRQ1, поэтому любое исключение
; (например, #GP или #PF) вызывало тройной fault и перезагрузку
; без единого сообщения. Теперь печатаем вектор и EIP.
;
; Стек на входе в общий обработчик:
;   [esp+0]  = номер вектора (толкаем сами)
;   [esp+4]  = код ошибки (или 0)
;   [esp+8]  = EIP
;   [esp+12] = CS
;   [esp+16] = EFLAGS
; ------------------------------------------------------------
%macro ISR_NOERR 1
global isr%1
isr%1:
    push dword 0
    push dword %1
    jmp isr_common
%endmacro

%macro ISR_ERR 1
global isr%1
isr%1:
    push dword %1
    jmp isr_common
%endmacro

ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31

isr_stub_table:
    dd isr0,  isr1,  isr2,  isr3,  isr4,  isr5,  isr6,  isr7
    dd isr8,  isr9,  isr10, isr11, isr12, isr13, isr14, isr15
    dd isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23
    dd isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31

isr_common:
    pusha
    mov eax, [esp + 32]     ; вектор
    mov edx, [esp + 40]     ; EIP
    push edx
    push eax
    call exception_handler
    cli
.hang:
    hlt
    jmp .hang

; ------------------------------------------------------------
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

; Заглушка для замаскированных IRQ: просто подтверждаем прерывание.
isr_irq_default:
    pusha
    mov al, 0x20
    out 0xA0, al
    out 0x20, al
    popa
    iretd

; Spurious IRQ7: EOI не отправляем (в 8259 нет in-service бита).
isr_irq7:
    pusha
    popa
    iretd

; Spurious IRQ15: подтверждаем только master, slave не трогаем.
isr_irq15:
    pusha
    mov al, 0x20
    out 0x20, al
    popa
    iretd
