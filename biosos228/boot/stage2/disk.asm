; disk.asm — чтение секторов через расширенный INT 13h (AH=42h)
; Используется из stage2.asm (real mode, 16 бит)

; Disk Address Packet (DAP) для INT 13h AH=42h
; Раскладка по спецификации IBM:
;   offset 0  : size of packet (0x10)
;   offset 1  : reserved (0)
;   offset 2  : number of sectors to transfer (word)
;   offset 4  : offset of buffer (word)
;   offset 6  : segment of buffer (word)
;   offset 8  : starting LBA (qword)
struc DAP
    .size:    resb 1
    .resv:    resb 1
    .count:   resw 1
    .offset:  resw 1
    .segment: resw 1
    .lba:     resq 1
endstruc

dap:
    istruc DAP
        at DAP.size,    db 0x10
        at DAP.resv,    db 0
        at DAP.count,   dw 0
        at DAP.offset,  dw 0
        at DAP.segment, dw 0
        at DAP.lba,     dq 0
    iend

; ------------------------------------------------------------
; read_sectors
;   Вход:  EAX = LBA, CX = число секторов, EDI = линейный адрес
;          (должен быть < 1 МБ, т.к. мы в real mode), DL = диск
;   Выход: AX = 1 при успехе, 0 при ошибке
;   Читает не более 127 секторов за раз (ограничение DAP в некоторых BIOS).
read_sectors:
    push ebx
    push esi
    push edi
    push dx                     ; DL = номер диска (int 0x13 его не гарантирует)

    mov ebx, eax                ; текущий LBA

.next_chunk:
    cmp cx, 0
    je .success

    mov ax, cx
    cmp ax, 127
    jbe .size_ok
    mov ax, 127
.size_ok:
    mov [dap + DAP.count], ax
    sub cx, ax

    ; буфер = EDI -> ES:BX
    mov si, di
    shr si, 4                   ; сегмент
    mov [dap + DAP.segment], si
    mov si, di
    and si, 0xF                 ; смещение
    mov [dap + DAP.offset], si
    mov [dap + DAP.lba], ebx

    pop  dx                     ; восстановить номер диска
    push dx
    mov si, dap
    mov ah, 0x42
    int 0x13
    jc .fail

    ; EDI += count*512, EBX += count (chunk был в AX)
    movzx eax, word [dap + DAP.count]   ; размер чанка в секторах
    add ebx, eax                        ; LBA += chunk
    shl eax, 9                          ; байты
    add edi, eax                        ; буфер += chunk*512
    jmp .next_chunk                     ; CX уже уменьшен выше

.fail:
    add sp, 2                   ; сбросить сохранённый DX
    xor ax, ax
    jmp .out
.success:
    add sp, 2                   ; сбросить сохранённый DX
    mov ax, 1
.out:
    pop edi
    pop esi
    pop ebx
    ret