; e820.asm — получение карты памяти (int 15h, AX=E820h)
; Fallback: int 15h, AX=E801h (если E820 не поддерживается)
; Используется из stage2.asm

MEMMAP_ADDR  equ 0x7000
SMAP_ENTRY   equ 24

; ------------------------------------------------------------
; get_e820
;   Выход: записи (по 24 байта) по адресу MEMMAP_ADDR,
;          BP = число записей, 0 при ошибке
get_e820:
    push eax
    push ebx
    push ecx
    push edx
    push edi
    push esi
    push ds
    push es

    xor bp, bp

    xor ax, ax
    mov ds, ax
    mov es, ax
    mov di, MEMMAP_ADDR
    xor ebx, ebx                ; continuation = 0

.loop:
    mov eax, 0xE820
    mov ecx, SMAP_ENTRY
    mov edx, 'SMAP'             ; 0x504D4153
    int 0x15
    jc .try_e801

    cmp eax, 'SMAP'
    jne .try_e801

    cmp ecx, 20
    jb .next                    ; запись без поля ACPI — тоже валидна
    ; принимаем запись
    add di, SMAP_ENTRY
    inc bp
    cmp di, MEMMAP_ADDR + 64*SMAP_ENTRY
    jae .done                   ; буфер полон

.next:
    test ebx, ebx
    jnz .loop

.done:
    pop es
    pop ds
    pop esi
    pop edi
    pop edx
    pop ecx
    pop ebx
    pop eax
    ret

; ------------------------------------------------------------
; Fallback: INT 15h, AX=E801h — возвращает размеры памяти
; в KB в AX/BX (1..16 МБ) и CX/DX (16 МБ..4 ГБ, в 64КБ блоках).
; Строим из этого две записи: available и reserved.
; ------------------------------------------------------------
.try_e801:
    ; сбросить DS/ES/DI — int 0x15 мог их испортить
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov di, MEMMAP_ADDR
    xor bp, bp

    xor ax, ax
    xor bx, bx
    xor cx, cx
    xor dx, dx
    mov ax, 0xE801
    int 0x15
    jc .e801_fail

    ; нормализовать: если AX=0 — данные в CX/DX (старый BIOS)
    test ax, ax
    jnz .e801_have_axbx
    mov ax, cx
    mov bx, dx
.e801_have_axbx:
    ; AX = KB 1..16MB, BX = KB 16MB..4GB (в блоках 64KB)
    ; строим запись 1: 0x00000000 .. (AX*1024 + 1MB) available
    mov edi, MEMMAP_ADDR

    ; запись 1: available от 0 до (1MB + AX*1024)
    mov dword [es:di + 0], 0x00000000      ; base low
    mov dword [es:di + 4], 0x00000000      ; base high
    movzx eax, ax
    shl eax, 10                             ; AX KB -> байты
    add eax, 0x100000                       ; + 1 МБ
    mov [es:di + 8], eax                    ; length low
    mov dword [es:di + 12], 0               ; length high
    mov dword [es:di + 16], 1               ; type = available
    mov dword [es:di + 20], 0               ; ACPI ext
    add di, SMAP_ENTRY
    inc bp

    ; запись 2: available от 16MB до (16MB + BX*64KB), если BX > 0
    movzx eax, bx
    test eax, eax
    jz .e801_done
    shl eax, 16                             ; BX * 64KB -> байты
    mov dword [es:di + 0], 0x01000000       ; base low = 16MB
    mov dword [es:di + 4], 0x00000000       ; base high
    mov [es:di + 8], eax                    ; length low
    mov dword [es:di + 12], 0               ; length high
    mov dword [es:di + 16], 1               ; type = available
    mov dword [es:di + 20], 0
    add di, SMAP_ENTRY
    inc bp
.e801_done:
    jmp .done

.e801_fail:
    xor bp, bp
    jmp .done