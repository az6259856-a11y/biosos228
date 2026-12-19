bits 16
org 0x7C00

STAGE2_ADDR    equ 0x8000
STAGE2_SECTORS equ 8     ; stage2 реально ~2.8 КБ, 8 секторов хватает

start:
    jmp 0x0000:main

main:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    cld

    mov [boot_drive], dl

    ; --- Проверка Extended INT 13h ---
    mov ah, 0x41
    mov bx, 0x55AA
    mov dl, [boot_drive]
    int 0x13
    jc disk_error

    cmp bx, 0xAA55
    jne disk_error

    test cx, 1
    jz disk_error

    ; --- Загрузка stage2 по LBA 1 ---
    mov si, disk_packet
    mov dl, [boot_drive]
    mov ah, 0x42
    int 0x13
    jc disk_error

    ; --- Передача управления stage2 ---
    mov dl, [boot_drive]
    jmp 0x0000:STAGE2_ADDR

; ------------------------------------------------------------
disk_error:
    mov si, error_msg

.print:
    lodsb
    test al, al
    jz .halt

    mov ah, 0x0E
    int 0x10
    jmp .print

.halt:
    cli
    hlt
    jmp .halt

; ------------------------------------------------------------
boot_drive:
    db 0

align 4

disk_packet:
    db 0x10
    db 0
    dw STAGE2_SECTORS
    dw STAGE2_ADDR
    dw 0
    dq 1

error_msg:
    db 'Disk loading error!', 0

times 446 - ($ - $$) db 0
times 64 db 0
dw 0xAA55