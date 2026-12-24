; vesa.asm — включение видеорежима VESA
; ВАЖНО: код int 0x10 работает ТОЛЬКО в real mode (16 бит).
; Вызывать до перехода в protected mode (из stage2).
;
; Режим выбирается не по «магическим» номерам, а по списку,
; который вернул сам BIOS (VbeInfoBlock.VideoModePtr). Ищем режим:
;   - supported (ModeAttributes bit 0)
;   - имеет LFB (ModeAttributes bit 7)
;   - 16, 24 или 32 бита на пиксель (ядро умеет все три)
;   - memory model = 6 (Direct Color)
;   - разрешение от 640x480 до 1920x1200
; Предпочтение: 1024x768 -> 800x600 -> 640x480 -> любое подходящее,
; при равном разрешении — 32bpp > 24bpp > 16bpp.
; Если ничего не найдено — возвращает AX=1 (ядро уйдёт в VGA-текст).

bits 16

; ------------------------------------------------------------
; vesa_set_mode
;   Вход:  ничего
;   Выход: AX = 0 при успехе, 1 при неудаче
;          mode_info заполнен для выбранного режима
vesa_set_mode:
    push bx
    push cx
    push dx
    push si
    push di
    push bp
    push ds
    push es
    push fs

    xor ax, ax
    mov ds, ax
    mov es, ax

    ; --- VBE controller info ---
    mov ax, 0x4F00
    mov di, vbe_info
    int 0x10
    cmp ax, 0x004F
    jne .fail

    ; подпись 'VESA'
    cmp dword [vbe_info], 0x41534556
    jne .fail

    ; --- указатель на список режимов (segment:offset) ---
    mov si, [vbe_info + 14]
    mov ax, [vbe_info + 16]
    mov fs, ax

    mov word [best_mode], 0xFFFF
    mov word [best_score], 0

.next_mode:
    mov cx, [fs:si]
    cmp cx, 0xFFFF
    je .scan_done
    add si, 2

    push si
    push fs
    push cx

    mov ax, 0x4F01
    mov di, mode_info
    int 0x10

    ; BIOS мог испортить DS/ES — восстановить
    push ax
    xor ax, ax
    mov ds, ax
    mov es, ax
    pop ax

    pop cx
    cmp ax, 0x004F
    jne .next_pop

    ; ModeAttributes: bit 0 = supported, bit 7 = LFB
    mov ax, [mode_info + 0]
    test ax, 0x0001
    jz .next_pop
    test ax, 0x0080
    jz .next_pop

    ; поддерживаемые глубины: 16/24/32 bpp (15bpp не поддерживаем)
    mov al, [mode_info + 25]
    cmp al, 16
    jb .next_pop
    cmp al, 32
    ja .next_pop
    cmp al, 15
    je .next_pop
    mov [cur_bpp], al

    ; memory model = 6 (Direct Color)
    cmp byte [mode_info + 27], 6
    jne .next_pop

    ; разумные границы разрешения
    mov ax, [mode_info + 18]        ; XResolution
    mov bx, [mode_info + 20]        ; YResolution
    cmp ax, 640
    jb .next_pop
    cmp bx, 480
    jb .next_pop
    cmp ax, 1920
    ja .next_pop
    cmp bx, 1200
    ja .next_pop

    ; --- оценка режима ---
    ; boot.txt может задать точное разрешение; если его нет, авто-выбор.
%if CFG_WIDTH > 0
    cmp ax, CFG_WIDTH
    jne .next_pop
    cmp bx, CFG_HEIGHT
    jne .next_pop
    mov dx, 2000                    ; точное совпадение с boot.txt
    jmp .score_bpp
%endif
.auto_score:
    mov dx, 500                     ; любое подходящее
    cmp ax, 1024
    jne .score_800
    cmp bx, 768
    jne .score_800
    mov dx, 1000                    ; идеал
    jmp .score_bpp
.score_800:
    cmp ax, 800
    jne .score_640
    cmp bx, 600
    jne .score_640
    mov dx, 900
    jmp .score_bpp
.score_640:
    cmp ax, 640
    jne .score_bpp
    cmp bx, 480
    jne .score_bpp
    mov dx, 800
.score_bpp:
    ; при равном разрешении предпочитаем 32 > 24 > 16 bpp
    movzx ax, byte [cur_bpp]
    cmp ax, 32
    je .bpp32
    cmp ax, 24
    je .bpp24
    mov ax, 1
    jmp .bpp_add
.bpp32:
    mov ax, 3
    jmp .bpp_add
.bpp24:
    mov ax, 2
.bpp_add:
    add dx, ax

    cmp dx, [best_score]
    jbe .next_pop
    mov [best_score], dx
    mov [best_mode], cx

.next_pop:
    pop fs
    pop si
    jmp .next_mode

.scan_done:
    mov cx, [best_mode]
    cmp cx, 0xFFFF
    je .fail

    ; --- заполнить mode_info для выбранного режима ---
    push cx
    mov ax, 0x4F01
    mov di, mode_info
    int 0x10
    push ax
    xor ax, ax
    mov ds, ax
    mov es, ax
    pop ax
    pop cx
    cmp ax, 0x004F
    jne .fail

    ; --- включить режим (bit 14 = использовать LFB) ---
    or  cx, 0x4000
    mov bx, cx
    mov ax, 0x4F02
    int 0x10
    cmp ax, 0x004F
    jne .fail

    xor ax, ax
    jmp .out

.fail:
    mov ax, 1

.out:
    pop fs
    pop es
    pop ds
    pop bp
    pop di
    pop si
    pop dx
    pop cx
    pop bx
    ret

align 4
vbe_info:   times 512 db 0

align 4
mode_info:  times 256 db 0

cur_bpp:    db 0
best_mode:  dw 0xFFFF
best_score: dw 0
