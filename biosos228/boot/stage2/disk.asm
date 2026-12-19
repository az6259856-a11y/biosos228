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
;   Читает не более 32 секторов за раз (надёжнее для USB-BIOS).
read_sectors:
    push ebx
    push esi
    push edi

    mov [read_drive], dl        ; BIOS может менять DL между вызовами
    mov ebx, eax                ; текущий LBA

.next_chunk:
    test cx, cx
    jz .success

    ; 32 сектора за вызов — столько же, сколько читает boot.asm.
    ; Некоторые USB-BIOS плохо переносят большие передачи (127 секторов),
    ; хотя boot.asm с 32 секторами у них работает.
    mov ax, cx
    cmp ax, 32
    jbe .size_ok
    mov ax, 32
.size_ok:
    mov [chunk_secs], ax        ; сколько читаем в этом куске
    mov byte [chunk_tries], 0

.read_attempt:
    ; Поля DAP заполняем заново перед КАЖДОЙ попыткой: некоторые
    ; BIOS при ошибке меняют count, и повтор читал бы меньше секторов.
    mov ax, [chunk_secs]
    mov [dap + DAP.count], ax

    ; буфер = EDI -> segment:offset.
    ; ВАЖНО: EDI — 32-битный линейный адрес. Раньше здесь брался
    ; только младший 16-битный регистр (mov si, di), поэтому адрес
    ; 0x10000 превращался в 0x0000 и ядро затирало IVT/BIOS data.
    mov eax, edi
    mov esi, eax
    and eax, 0x0F               ; смещение внутри параграфа
    mov [dap + DAP.offset], ax
    shr esi, 4                  ; сегмент
    mov [dap + DAP.segment], si
    mov [dap + DAP.lba], ebx

    push cx
    push ebx
    push edi
    mov dl, [read_drive]
    mov si, dap
    mov ah, 0x42
    int 0x13

    ; BIOS может испортить DS/ES — возвращаем плоскую модель
    jc .io_error
    xor ax, ax
    mov ds, ax
    mov es, ax
    pop edi
    pop ebx
    pop cx
    jmp .advance

.io_error:
    ; AH = код ошибки BIOS; сохраняем его, восстановив DS.
    push ax
    xor ax, ax
    mov ds, ax
    mov es, ax
    pop ax
    mov [disk_err], ah
    pop edi
    pop ebx
    pop cx

    ; USB-BIOS часто выдаёт разовую ошибку — повторяем этот же кусок.
    inc byte [chunk_tries]
    cmp byte [chunk_tries], 5
    jae .fail
    xor ax, ax
    mov dl, [read_drive]
    int 0x13                    ; reset disk
    jmp .read_attempt

.advance:
    ; EDI += count*512, EBX += count (секторов, не байт!)
    movzx eax, word [chunk_secs]
    sub cx, ax
    shl eax, 9
    add edi, eax
    shr eax, 9
    add ebx, eax
    jmp .next_chunk

.fail:
    xor ax, ax
    jmp .out
.success:
    mov ax, 1
.out:
    pop edi
    pop esi
    pop ebx
    ret

read_drive:   db 0
disk_err:     db 0
chunk_tries:  db 0
chunk_secs:   dw 0
