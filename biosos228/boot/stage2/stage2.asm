; ============================================================
; stage2.asm — второй этап загрузчика (real mode, 16 бит)
; Загружается boot.asm на адрес 0x8000 (LBA 1, 32 сектора)
; Задачи: A20 -> E820 -> VESA -> загрузка ядра -> Protected Mode
;
; A20: принудительно выполняем ВСЕ методы подряд, не доверяя
; a20_test (на старых BIOS он врёт из-за EBDA в 0x0500).
; VESA: перебор режимов (см. vesa.asm). Если VESA не удался —
; продолжаем загрузку, ядро выведет текст через VGA 0xB8000.
;
; Отладочные символы (выводятся через int 0x10 AH=0x0E):
;   K = ядро загружено (read_sectors вернул успех)
;   G = GDT загружен (lgdt выполнен)
;   P = PE установлен (CR0.PE = 1), сейчас будет jmp в PM
; ============================================================
bits 16
org 0x8000

KERNEL_ADDR    equ 0x10000
KERNEL_LBA     equ 33          ; сразу после stage2 (LBA 1..32)
KERNEL_SECTORS equ 128         ; 64 КБ максимум для ядра

; boot_info (передаётся ядру по адресу 0x6000):
;  +0  word  width
;  +2  word  height
;  +4  dword framebuffer (LFB), 0 если VESA не удался
;  +8  dword pitch (байт на строку)
;  +12 word  bpp
;  +14 word  memmap_count
BOOT_INFO equ 0x6000

jmp start

%include "disk.asm"
%include "e820.asm"
%include "vesa.asm"

; ------------------------------------------------------------
start:
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x8000
    cld

    mov [boot_drive], dl

    mov si, msg_stage2
    call print16

    ; --- 1. A20: принудительный каскад, без доверия тесту ---
    call enable_a20
    mov si, msg_a20_done
    call print16

    ; --- 2. Карта памяти ---
    call get_e820
    mov [memmap_count], bp
    cmp bp, 0
    jne .e820_ok
    mov si, msg_e820_fail
    call print16
    jmp .halt
.e820_ok:
    mov si, msg_e820_ok
    call print16

    ; --- 3. VESA (только в real mode, до PM!) ---
    call vesa_set_mode
    test ax, ax
    jz .vesa_ok
    ; VESA не удался — не halt, продолжаем. Ядро выведет через VGA.
    mov si, msg_vesa_fail
    call print16
    ; boot_info: framebuffer = 0, bpp = 0
    xor ax, ax
    mov es, ax
    mov dword [es:BOOT_INFO + 0], 0   ; width/height = 0
    mov dword [es:BOOT_INFO + 4], 0   ; framebuffer = 0
    mov dword [es:BOOT_INFO + 8], 0   ; pitch = 0
    mov word  [es:BOOT_INFO + 12], 0  ; bpp = 0
    jmp .vesa_done
.vesa_ok:
    xor ax, ax
    mov es, ax
    mov ax, [mode_info + 18]        ; XResolution
    mov [es:BOOT_INFO + 0], ax
    mov ax, [mode_info + 20]        ; YResolution
    mov [es:BOOT_INFO + 2], ax
    mov eax, [mode_info + 40]       ; PhysBasePtr (LFB)
    mov [es:BOOT_INFO + 4], eax
    movzx eax, word [mode_info + 16] ; BytesPerScanLine
    mov [es:BOOT_INFO + 8], eax
    mov ax, [mode_info + 25]        ; BitsPerPixel
    mov [es:BOOT_INFO + 12], ax
    mov si, msg_vesa_ok
    call print16

.vesa_done:
    mov ax, [memmap_count]
    xor cx, cx
    mov es, cx
    mov [es:BOOT_INFO + 14], ax

    ; --- 4. Загружаем ядро (LBA 33) -> 0x10000 ---
    mov eax, KERNEL_LBA
    mov cx, KERNEL_SECTORS
    mov edi, KERNEL_ADDR
    mov dl, [boot_drive]
        mov al, [boot_drive]
    add al, '0'          ; 0x80 → '0', 0x81 → '1' (грубо, но видно)
    mov ah, 0x0E
    int 0x10
    call read_sectors
    test ax, ax
    jnz .kernel_ok
    mov si, msg_kernel_fail
    call print16
    jmp .halt
.kernel_ok:
    mov si, msg_kernel_ok
    call print16

    ; ============ СТОП 1: ядро загружено ============
    mov al, 'K'
    mov ah, 0x0E
    int 0x10
    xor ax, ax
    int 0x16            ; ждём клавишу
    ; ================================================

    ; --- 5. Protected Mode ---
    cli
    lgdt [gdt_ptr]

    ; ============ СТОП 2: GDT загружен ============
    mov al, 'G'
    mov ah, 0x0E
    int 0x10
    xor ax, ax
    int 0x16            ; ждём клавишу
    ; ==============================================

    mov eax, cr0
    or  eax, 1
    mov cr0, eax

    ; ============ СТОП 3: PE установлен ============
    ; ВНИМАНИЕ: int 0x10 и int 0x16 работают только в real mode!
    ; После mov cr0 с PE=1 мы уже в protected mode, поэтому
    ; НЕЛЬЗЯ вызывать int 0x10/int 0x16 здесь — будет тройная ошибка.
    ; Поэтому просто выводим 'P' через прямой доступ к 0xB8000:
    mov byte [0xB8000 + 80*24*2], 'P'
    mov byte [0xB8000 + 80*24*2 + 1], 0x1F  ; атрибут: белый на синем
    ; И висим здесь, чтобы вы увидели 'P' внизу экрана.
.hang_after_p:
    cli
    hlt
    jmp .hang_after_p
    ; ================================================

    jmp 0x08:pm_start

.halt:
    cli
    hlt
    jmp .halt

; ------------------------------------------------------------
print16:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0E
    int 0x10
    jmp print16
.done:
    ret

; ------------------------------------------------------------
; enable_a20
; Принудительно выполняет ВСЕ методы подряд. Не полагается на
; a20_test — на старых BIOS он даёт ложный отрицательный
; результат из-за EBDA в области 0x0500.
; ------------------------------------------------------------
enable_a20:
    ; --- Метод 1: BIOS INT 15h, AX=2401h ---
    mov ax, 0x2401
    int 0x15

    ; --- Метод 2: Fast A20 (port 0x92) ---
    in  al, 0x92
    test al, 2
    jnz .skip_92
    or  al, 2
    and al, 0xFE          ; не сбрасывать систему (бит 0 = reset)
    out 0x92, al
.skip_92:

    ; --- Метод 3: контроллер клавиатуры (8042) ---
    cli
    call kbc_wait_input
    mov al, 0xAD          ; отключить клавиатуру
    out 0x64, al
    call kbc_wait_input
    mov al, 0xD0          ; прочитать выходной порт
    out 0x64, al
    call kbc_wait_output
    in  al, 0x60
    push ax
    call kbc_wait_input
    mov al, 0xD1          ; записать в выходной порт
    out 0x64, al
    call kbc_wait_input
    pop ax
    or  al, 2             ; установить бит A20
    out 0x60, al
    call kbc_wait_input
    mov al, 0xAE          ; снова включить клавиатуру
    out 0x64, al
    sti

    ret

; ------------------------------------------------------------
kbc_wait_input:
    in  al, 0x64
    test al, 2
    jnz kbc_wait_input
    ret

kbc_wait_output:
    in  al, 0x64
    test al, 1
    jz  kbc_wait_output
    ret

; ------------------------------------------------------------
gdt:
    dq 0
    dw 0xFFFF, 0x0000, 0x9A00, 0x00CF
    dw 0xFFFF, 0x0000, 0x9200, 0x00CF
gdt_end:

gdt_ptr:
    dw gdt_end - gdt - 1
    dd gdt

; ------------------------------------------------------------
bits 32
pm_start:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000

    mov eax, cr0
    and eax, ~(1 << 2)
    or  eax, 1 << 1
    mov cr0, eax
    mov eax, cr4
    or  eax, 3 << 9
    mov cr4, eax

    jmp KERNEL_ADDR             ; ядро, у него метка _start

; ------------------------------------------------------------
boot_drive:    db 0
memmap_count:  dw 0

msg_stage2:      db 13, 10, 'UltraZumerskayaOS stage2', 13, 10, 0
msg_a20_done:    db 'A20: forced all methods', 13, 10, 0
msg_e820_ok:     db 'E820: memory map OK', 13, 10, 0
msg_e820_fail:   db 'E820: FAILED', 13, 10, 0
msg_vesa_ok:     db 'VESA: mode OK', 13, 10, 0
msg_vesa_fail:   db 'VESA: MODE FAILED (VGA fallback)', 13, 10, 0
msg_kernel_ok:   db 'Kernel loaded, entering PM...', 13, 10, 0
msg_kernel_fail: db 'KERNEL LOAD ERROR', 13, 10, 0

times 32*512 - ($ - $$) db 0