; entry.asm — единственная гарантированная точка входа ядра.
;
; Линкер кладёт секцию .text.entry ПЕРВОЙ (см. linker*.ld), поэтому
; _start всегда оказывается по адресу 0x10000 — независимо от порядка
; объектных файлов и версии компилятора.
;
; Раскладка начала kernel.bin:
;   +0  jmp short .entry
;   +2  nop / nop
;   +4  dword 0x5A4F5355  ('USOZ') — сигнатура для stage2
;   +8  .entry: call kernel_main
;
; stage2 проверяет сигнатуру до перехода в protected mode: если её нет,
; выводится "KERNEL ENTRY BAD" вместо зависания на произвольном коде.

bits 32

section .text.entry
global _start
extern kernel_main

_start:
    jmp short .entry
    nop
    nop
    dd 0x5A4F5355

.entry:
    call kernel_main

.halt:
    cli
    hlt
    jmp .halt
