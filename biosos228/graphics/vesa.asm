; vesa.asm — включение видеорежима VESA с перебором режимов
; ВАЖНО: код int 0x10 работает ТОЛЬКО в real mode (16 бит).
; Вызывать до перехода в protected mode (из stage2).
;
; Перебирает список кандидатов (1024x768x32, 800x600x32,
; 640x480x32, 1024x768x24, ...) и берёт первый, который:
;   - supported (ModeAttributes bit 0)
;   - имеет LFB (ModeAttributes bit 7)
;   - совпадает по bpp
;   - memory model = 6 (Direct Color)
; Если ни один не подошёл — возвращает AX=1.

bits 16

; Формат записи: dw mode_number, db bpp (3 байта). 0xFFFF — конец.
mode_list:
    dw 0x118, 32
    dw 0x115, 32
    dw 0x112, 32
    dw 0x118, 24
    dw 0x115, 24
    dw 0x112, 24
    dw 0xFFFF, 0

; ------------------------------------------------------------
; vesa_set_mode
;   Вход:  ничего
;   Выход: AX = 0 при успехе, 1 при неудаче
;          mode_info заполнен для выбранного режима
vesa_set_mode:
    push di
    push es
    push si
    push cx
    push bx

    ; VBE controller info
    mov ax, 0x4F00
    mov di, vbe_info
    int 0x10
    cmp ax, 0x004F
    jne .fail

    mov si, mode_list
.try_next:
    mov cx, [si]
    cmp cx, 0xFFFF
    je .fail                    ; список кончился
    mov bl, [si + 2]            ; желаемый bpp

    ; mode info
    push cx
    and cx, 0x3FFF
    mov ax, 0x4F01
    mov di, mode_info
    int 0x10
    pop cx
    cmp ax, 0x004F
    jne .skip

    ; ModeAttributes: bit 0 = supported, bit 7 = LFB
    mov ax, [mode_info + 0]
    test ax, 0x0001
    jz .skip
    test ax, 0x0080
    jz .skip

    ; bpp
    cmp byte [mode_info + 25], bl
    jne .skip

    ; memory model = 6 (Direct Color)
    cmp byte [mode_info + 27], 6
    jne .skip

    ; попробовать включить (bit 14 = LFB flag)
    push cx
    or  cx, 0x4000
    mov ax, 0x4F02
    int 0x10
    pop cx
    cmp ax, 0x004F
    jne .skip

    ; --- fixing banked windows (bochs/vbe2 DISPI: LFB disabled by default) ---
    ; if WinAttributes bit 1 (supported) -> set window A and B to 0
    mov word [es:mode_info + 6], 0   ; WinA = 0
    mov byte [es:mode_info + 14], 0  ; WinB = 0
    mov ax, 0x4F05
    xor bx, bx                       ; window A, position 0
    int 0x10
    mov ax, 0x4F05
    mov bx, 1                        ; window B, position 0
    int 0x10

    ; success
    xor ax, ax
    jmp .out

.skip:
    add si, 3                   ; dw + db = 3 байта
    jmp .try_next

.fail:
    mov ax, 1
.out:
    pop bx
    pop cx
    pop si
    pop es
    pop di
    ret

align 4
vbe_info:   times 512 db 0

align 4
mode_info:  times 256 db 0