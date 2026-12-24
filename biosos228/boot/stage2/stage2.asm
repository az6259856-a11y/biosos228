; ============================================================
; stage2.asm — второй этап загрузчика (real mode, 16 бит)
; Загружается boot.asm на адрес 0x8000 (LBA 1, 8 секторов)
; Задачи: A20 -> E820 -> VESA -> загрузка ядра -> Protected Mode
;
; A20: принудительно выполняем ВСЕ методы подряд.
; VESA включаем ДО загрузки ядра: некоторые VBE BIOS используют
; память в районе 0x10000 как scratch и могут затереть ядро.
; Если VESA не удался — продолжаем, ядро выведет текст через VGA 0xB8000.
; Диагностика до VESA видна в текстовом режиме; если не удастся
; загрузить ядро уже после VESA, переключаемся обратно в текст.
; ============================================================
bits 16
org 0x8000

KERNEL_ADDR    equ 0x10000
KERNEL_LBA     equ 33          ; LBA 32 — метаданные, 33.. — само ядро
META_LBA       equ 32
KRNL_MAGIC     equ 0x4C4E524B  ; 'KRNL' в метаданных LBA 32
KERNEL_SECTORS equ 128         ; fallback, если нет метаданных на LBA 32
STAGE_BUF      equ 0x9000      ; 4 КБ прямо за stage2, ниже 64 КБ
ALT_BUF        equ 0x2000      ; альтернативный буфер для кривых USB-BIOS

; boot_info (передаётся ядру по адресу 0x6000):
;  +0  word  width
;  +2  word  height
;  +4  dword framebuffer (LFB), 0 если VESA не удался
;  +8  dword pitch (байт на строку)
;  +12 word  bpp
;  +14 word  memmap_count
;  +16 byte  boot_drive
;  +17 byte  reserved
;  +20 dword kernel_lba
BOOT_INFO equ 0x6000

jmp start

%include "boot_config.asm"
%include "disk.asm"
%include "e820.asm"
%include "vesa.asm"

; ------------------------------------------------------------
start:
    xor ax, ax
    mov ds, ax
    mov es, ax
    ; Стек — в верхней части conventional memory, чтобы вызовы BIOS
    ; (VESA/E820) не затирали boot_info и таблицу памяти ниже 0x8000.
    ; SS:SP = 0x8000:0xFF00 -> линейный адрес 0x8FF00.
    mov ax, 0x8000
    mov ss, ax
    mov sp, 0xFF00
    cld

    mov [boot_drive], dl

    mov si, msg_stage2
    call print16

    ; --- 1. A20 ---
    call enable_a20
    mov si, msg_a20_done
    call print16

    ; --- 2. Сразу читаем ядро, пока BIOS ещё «дружит» с USB.
    ; VESA и E820 идут после: некоторые BIOS ломают USB-эмуляцию int 13h
    ; после int 10h/15h, и чтение «успешно» возвращает нули.
    jmp kernel_loader

e820_stage:
    ; --- 3. Карта памяти ---
    call get_e820
    mov [memmap_count], bp
    cmp bp, 0
    jne .e820_ok
    mov si, msg_e820_fail
    call print16
    jmp .e820_done                 ; не останавливаемся: ядро получит count=0
.e820_ok:
    mov si, msg_e820_ok
    call print16
.e820_done:

    ; --- 4. Дополняем boot_info ---
    mov ax, [memmap_count]
    xor cx, cx
    mov es, cx
    mov [es:BOOT_INFO + 14], ax
    mov al, [boot_drive]
    mov [es:BOOT_INFO + 16], al
    mov dword [es:BOOT_INFO + 20], KERNEL_LBA

    ; --- 5. Теперь VESA ---
    ; Обратная проблема (VBE использует 0x10000 как scratch и затирает
    ; ядро) тоже закрыта: после смены режима сумма проверяется ещё раз,
    ; и при несовпадении ядро перечитывается без повторной смены режима.

vesa_setup:
    mov si, msg_vesa_try
    call print16
    call vesa_set_mode
    test ax, ax
    jz .vesa_ok
    mov si, msg_vesa_fail
    call print16
    xor ax, ax
    mov es, ax
    mov dword [es:BOOT_INFO + 0], 0
    mov dword [es:BOOT_INFO + 4], 0
    mov dword [es:BOOT_INFO + 8], 0
    mov word  [es:BOOT_INFO + 12], 0
    jmp .vesa_done
.vesa_ok:
    xor ax, ax
    mov es, ax
    mov ax, [mode_info + 18]         ; XResolution
    mov [es:BOOT_INFO + 0], ax
    mov ax, [mode_info + 20]         ; YResolution
    mov [es:BOOT_INFO + 2], ax
    mov eax, [mode_info + 40]        ; PhysBasePtr (LFB)
    mov [es:BOOT_INFO + 4], eax
    movzx eax, word [mode_info + 16] ; BytesPerScanLine
    mov [es:BOOT_INFO + 8], eax
    movzx ax, byte [mode_info + 25]  ; BitsPerPixel (1 байт!)
    mov [es:BOOT_INFO + 12], ax
    mov si, msg_vesa_ok
    call print16                     ; в графике не видно, но безвредно

    ; --- проверяем, что VBE вернул вменяемые данные ---
    ; Если BIOS соврал, ядро должно уйти в VGA-текст. Но вернуть
    ; текстовый режим из protected mode нельзя, поэтому проверяем
    ; здесь и заранее переключаемся обратно в текст, чтобы авария
    ; была видна, а не оставалась «зависанием на последней строке».
    mov ax, [es:BOOT_INFO + 0]       ; width
    cmp ax, 320
    jb .vesa_bad
    cmp ax, 4096
    ja .vesa_bad
    mov bx, [es:BOOT_INFO + 2]       ; height
    cmp bx, 200
    jb .vesa_bad
    cmp bx, 2160
    ja .vesa_bad

    movzx ecx, word [es:BOOT_INFO + 12]  ; bpp
    mov dx, 2
    cmp cx, 16
    je .vesa_chk_pitch
    mov dx, 3
    cmp cx, 24
    je .vesa_chk_pitch
    mov dx, 4
    cmp cx, 32
    je .vesa_chk_pitch
    jmp .vesa_bad
.vesa_chk_pitch:
    movzx eax, word [es:BOOT_INFO + 0]   ; width
    movzx edx, dx                        ; байт на пиксель
    imul eax, edx
    mov edx, [es:BOOT_INFO + 8]          ; pitch
    cmp edx, eax
    jb .vesa_bad
    cmp edx, 32768
    ja .vesa_bad

    mov eax, [es:BOOT_INFO + 4]          ; LFB
    cmp eax, 0x100000
    jb .vesa_bad
    jmp .vesa_done

.vesa_bad:
    call back_to_text
    xor ax, ax
    mov es, ax
    mov dword [es:BOOT_INFO + 0], 0
    mov dword [es:BOOT_INFO + 4], 0
    mov dword [es:BOOT_INFO + 8], 0
    mov word  [es:BOOT_INFO + 12], 0
    mov si, msg_vesa_bad
    call print16

.vesa_done:
    jmp kernel_loader.post_vesa

    ; --- 5. Метаданные ядра (LBA 32) ---
    ; build.sh пишет в LBA 32:
    ;   +0 dword размер kernel.bin в байтах
    ;   +4 dword сумма всех байт (mod 2^32)
    ;   +8 dword 'KRNL'
    ; При отсутствии/ошибке метаданных загрузку не продолжаем:
    ; иначе пустое ядро выглядело бы как случайная ENTRY BAD.
    ; USB-BIOS иногда «успешно» читает мусор, поэтому после загрузки
    ; ядро проверяется по сумме, а при несовпадении пробуются другие
    ; способы чтения (размер куска и адрес буфера).
kernel_loader:
    inc byte [attempt]
    mov dword [got_sum], 0xFFFFFFFF
    mov dword [fail_lba], KERNEL_LBA
    mov dword [kern_size], KERNEL_SECTORS*512
    mov dword [expect_sum], 0
    mov byte [have_sum], 0
    mov word [kernel_secs], KERNEL_SECTORS

    call disk_reset
    mov eax, META_LBA
    mov cx, 1
    mov edi, ksec_buf
    mov dl, [boot_drive]
    call read_sectors
    test ax, ax
    jz .meta_bad
    cmp dword [ksec_buf + 8], KRNL_MAGIC
    jne .meta_bad
    mov eax, [ksec_buf + 0]
    cmp eax, 512
    jb .meta_bad
    cmp eax, KERNEL_SECTORS*512
    ja .meta_bad
    mov [kern_size], eax
    add eax, 511
    shr eax, 9
    mov [kernel_secs], ax
    mov eax, [ksec_buf + 4]
    mov [expect_sum], eax
    mov byte [have_sum], 1
    jmp .meta_done
.meta_done:
    jmp .metadata_ready
.meta_bad:
    call back_to_text
    mov si, msg_meta_bad
    call print16
    mov si, msg_prompt
    call print16
    call wait_key
    mov byte [vesa_on], 0
    jmp kernel_loader
.metadata_ready:

    ; --- 6. Читаем ядро (LBA 33) -> 0x10000, пока сумма не сойдётся ---
    mov byte [strategy], 0
.try_strategy:
    call disk_reset
    mov byte [disk_err], 0
    mov byte [load_chunk_max], 8
    mov word [load_buf], STAGE_BUF
    test byte [strategy], 1
    jz .st_buf
    mov byte [load_chunk_max], 1
.st_buf:
    cmp byte [strategy], 2
    jb .st_load
    mov word [load_buf], ALT_BUF
.st_load:
    call load_kernel_staged
    test ax, ax
    jz .st_bad
    cmp byte [have_sum], 0
    je .st_good
    call kernel_checksum
    cmp eax, [expect_sum]
    je .st_good
    mov [got_sum], eax
.st_bad:
    inc byte [strategy]
    cmp byte [strategy], 4
    jb .try_strategy

    ; --- все способы не помогли: диагностика и повтор ---
    call back_to_text
    mov si, msg_load_fail
    call print16
    mov si, msg_size
    call print16
    mov eax, [kern_size]
    call print_hex32
    mov si, msg_want
    call print16
    mov eax, [expect_sum]
    call print_hex32
    mov si, msg_got
    call print16
    mov eax, [got_sum]
    call print_hex32
    mov si, msg_bios
    call print16
    mov al, [disk_err]
    call print_hex8
    mov si, msg_flat
    call print16
    mov eax, [fail_lba]
    call print_hex32
    mov si, msg_attempt
    call print16
    mov al, [attempt]
    call print_hex8
    mov si, msg_prompt
    call print16
    call wait_key
    mov byte [vesa_on], 0       ; мы вернулись в текстовый режим
    jmp kernel_loader

.st_good:
.loaded:
    ; Ядро прочитано и сумма сошлась. Если VESA ещё не включён —
    ; включаем его сейчас; если уже включён (перечитывали после VBE) —
    ; сразу проверяем, не затёр ли VBE ядро.
    cmp byte [vesa_on], 0
    jne .post_vesa
    jmp e820_stage

.post_vesa:
    ; Некоторые VBE BIOS используют 0x10000 как scratch при смене
    ; режима. Проверяем сумму ещё раз и при несовпадении перечитываем
    ; ядро уже без повторной смены видеорежима.
    cmp byte [have_sum], 0
    je .entry_check
    call kernel_checksum
    cmp eax, [expect_sum]
    je .entry_check
    mov [got_sum], eax
    mov byte [vesa_on], 1
    jmp kernel_loader

.entry_check:
    ; Проверяем сигнатуру точки входа ядра. Она лежит в .text.entry
    ; (первые байты kernel.bin): jmp kernel_main + dword 'USOZ'.
    ; ВАЖНО: в 16-битном режиме адрес 0x10004 не влезает в disp16,
    ; поэтому читаем через EBX (address-size prefix 67).
    mov ebx, KERNEL_ADDR + 4
    cmp dword [ebx], 0x5A4F5355
    jne .entry_bad

    mov si, msg_kernel_ok
    call print16

    ; --- 7. Protected Mode ---
    cli
    lgdt [gdt_ptr]
    mov eax, cr0
    or  eax, 1                      ; только PE: EM/MP/CR4 не трогаем,
    mov cr0, eax                    ; иначе #GP на CPU без SSE
    jmp 0x08:pm_start

.entry_bad:
    call back_to_text
    mov si, msg_entry_bad
    call print16
    mov ebx, KERNEL_ADDR + 4
    mov eax, [ebx]
    call print_hex32
    mov si, msg_prompt
    call print16
    call wait_key
    mov byte [vesa_on], 0
    jmp kernel_loader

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
; Вернуться в текстовый режим 80x25 (если уже включена графика),
; чтобы показать сообщение об ошибке загрузки ядра.
back_to_text:
    mov ax, 0x0003
    int 0x10
    ret

; ------------------------------------------------------------
; AL -> два hex-символа в текстовом режиме
; (BL хранит исходный байт: int 10h портит AH)
print_hex8:
    push bx
    push ax
    mov bl, al
    shr al, 4
    call .nib
    mov al, bl
    and al, 0x0F
    call .nib
    pop ax
    pop bx
    ret
.nib:
    cmp al, 10
    jb .digit
    add al, 'A' - 10
    jmp .out
.digit:
    add al, '0'
.out:
    mov ah, 0x0E
    int 0x10
    ret

; ------------------------------------------------------------
; AX -> четыре hex-символа, EAX -> восемь hex-символов (текстовый режим)
print_hex16:
    push ax
    mov al, ah
    call print_hex8
    pop ax
    call print_hex8
    ret

print_hex32:
    push eax
    shr eax, 16
    call print_hex16
    pop eax
    call print_hex16
    ret

; ------------------------------------------------------------
; Загрузить [kernel_secs] секторов с LBA KERNEL_LBA на KERNEL_ADDR.
;
; Читаем кусками не более [load_chunk_max] секторов в STAGE_BUF
; (0x9000, ниже 64 КБ) и сами копируем на 0x10000 через ES:DI.
; Так обходим USB-BIOS, которые не умеют читать в буфер >= 0x10000
; или путают сегмент/смещение выше 64 КБ.
;
; Возврат: AX = 1 — успех, 0 — ошибка.
; ------------------------------------------------------------
load_kernel_staged:
    push ds
    push es
    push si
    push di
    push cx
    push dx
    push bx

    mov dword [load_lba], KERNEL_LBA
    mov ax, [kernel_secs]
    mov [load_remaining], ax
    mov word [dest_seg], KERNEL_ADDR >> 4

.loop:
    mov ax, [load_remaining]
    test ax, ax
    jz .success

    ; chunk = min(remaining, load_chunk_max)
    movzx bx, byte [load_chunk_max]
    cmp ax, bx
    jbe .have_chunk
    mov ax, bx
.have_chunk:
    mov [load_chunk], ax

    ; --- читаем кусок в [load_buf] ---
    mov eax, [load_lba]
    mov cx, [load_chunk]
    movzx edi, word [load_buf]
    mov dl, [boot_drive]
    call read_sectors
    test ax, ax
    jz .fail

    ; --- копируем chunk*512 байт: буфер -> dest_seg:0 ---
    movzx eax, word [load_chunk]
    shl eax, 9                  ; байт
    mov cx, ax
    shr cx, 1                   ; слов
    xor ax, ax
    mov ds, ax
    mov es, [dest_seg]
    mov si, [load_buf]
    xor di, di
    cld
    rep movsw

    ; снова плоские сегменты
    xor ax, ax
    mov ds, ax
    mov es, ax

    ; --- продвигаем LBA, остаток и адрес назначения ---
    movzx eax, word [load_chunk]
    add dword [load_lba], eax
    sub word [load_remaining], ax
    movzx eax, word [load_chunk]
    shl eax, 5                  ; 512 байт = 32 параграфа
    add word [dest_seg], ax
    jmp .loop

.success:
    mov ax, 1
    jmp .out
.fail:
    mov eax, [load_lba]
    mov [fail_lba], eax
    xor ax, ax
.out:
    pop bx
    pop dx
    pop cx
    pop di
    pop si
    pop es
    pop ds
    ret

; ------------------------------------------------------------
; Сброс диска + пауза ~110 мс. USB-картридерам нужно время после
; ошибки, иначе следующий int 13h снова вернёт мусор.
disk_reset:
    push ax
    push dx
    xor ax, ax
    mov dl, [boot_drive]
    int 0x13
    mov ax, 2
    call delay_ticks
    pop dx
    pop ax
    ret

; ------------------------------------------------------------
; AX = сколько тиков (18.2 Гц) подождать
delay_ticks:
    push ds
    push eax
    push ebx
    xor bx, bx
    mov ds, bx
    movzx ebx, ax
    mov eax, [0x46C]
    add ebx, eax
.dt:
    mov eax, [0x46C]
    cmp eax, ebx
    jb .dt
    pop ebx
    pop eax
    pop ds
    ret

; ------------------------------------------------------------
; Сумма всех байт ядра (по [kern_size] байт с KERNEL_ADDR).
; Выход: EAX = сумма mod 2^32. Порча данных в 16-битном режиме:
; ESI больше 0xFFFF, поэтому читаем через 32-битный регистр.
kernel_checksum:
    push esi
    push ecx
    push edx
    xor edx, edx
    mov esi, KERNEL_ADDR
    mov ecx, [kern_size]
.ck_loop:
    test ecx, ecx
    jz .ck_done
    movzx eax, byte [esi]
    add edx, eax
    inc esi
    dec ecx
    jmp .ck_loop
.ck_done:
    mov eax, edx
    pop edx
    pop ecx
    pop esi
    ret

; ------------------------------------------------------------
; Ждём клавишу максимум ~3 секунды, иначе просто повторяем загрузку.
; Esc — перезагрузка (int 19h). Без клавиатуры цикл не встанет.
wait_key:
    push ds
    push eax
    push ebx
    xor bx, bx
    mov ds, bx
    mov eax, [0x46C]
    add eax, 55
    mov ebx, eax
.wk:
    mov ah, 0x01
    int 0x16
    jnz .wk_key
    mov eax, [0x46C]
    cmp eax, ebx
    jb .wk
    pop ebx
    pop eax
    pop ds
    ret
.wk_key:
    xor ah, ah
    int 0x16                    ; забрать клавишу из буфера BIOS
    cmp al, 27
    jne .wk_out
    int 0x19                    ; Esc — перезагрузка
.wk_out:
    pop ebx
    pop eax
    pop ds
    ret

; ------------------------------------------------------------
enable_a20:
    mov ax, 0x2401
    int 0x15
    in  al, 0x92
    test al, 2
    jnz .skip_92
    or  al, 2
    and al, 0xFE
    out 0x92, al
.skip_92:
    cli
    call kbc_wait_input
    mov al, 0xAD
    out 0x64, al
    call kbc_wait_input
    mov al, 0xD0
    out 0x64, al
    call kbc_wait_output
    in  al, 0x60
    push ax
    call kbc_wait_input
    mov al, 0xD1
    out 0x64, al
    call kbc_wait_input
    pop ax
    or  al, 2
    out 0x60, al
    call kbc_wait_input
    mov al, 0xAE
    out 0x64, al
    sti
    ret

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

    ; Никаких CR4/SSE: ядро собрано с -mno-sse и не использует FPU.
    ; Запись в CR4 на старом CPU без SSE даёт #GP и тройной fault.
    jmp KERNEL_ADDR

; ------------------------------------------------------------
boot_drive:    db 0
memmap_count:  dw 0
kernel_secs:   dw KERNEL_SECTORS
load_chunk_max: db 8
load_chunk:    dw 0
load_remaining: dw 0
load_lba:      dd 0
dest_seg:      dw 0
load_buf:      dw STAGE_BUF
strategy:      db 0
attempt:       db 0
have_sum:      db 0
vesa_on:       db 0
kern_size:     dd 0
expect_sum:    dd 0
got_sum:       dd 0
fail_lba:      dd 0

align 4
ksec_buf:      times 512 db 0

msg_stage2:      db 13, 10, 'UltraZumerskayaOS stage2', 13, 10, 0
msg_a20_done:    db 'UZOS BUILD 20261224B', 13, 10, 0
msg_e820_ok:     db 'E820: memory map OK', 13, 10, 0
msg_e820_fail:   db 'E820: FAILED (continuing with count=0)', 13, 10, 0
msg_vesa_try:    db 'VESA: switching to graphics...', 13, 10, 0
msg_vesa_ok:     db 'VESA: mode OK', 13, 10, 0
msg_vesa_bad:    db 'VESA: BAD MODE DATA (text fallback)', 13, 10, 0
msg_vesa_fail:   db 'VESA: MODE FAILED (VGA fallback)', 13, 10, 0
msg_kernel_ok:   db 'Kernel loaded, entering PM...', 13, 10, 0
msg_entry_bad:   db 13, 10, 'KERNEL ENTRY BAD. dword=0x', 0
msg_meta_bad:    db 13, 10, 'KERNEL METADATA BAD/UNREADABLE. Rebuild and reflash image.', 13, 10, 0
msg_load_fail:   db 13, 10, 'KERNEL LOAD FAILED (bad data)', 13, 10, 0
msg_size:        db 'size=', 0
msg_want:        db ' want=', 0
msg_got:         db ' got=', 0
msg_bios:        db ' bios=', 0
msg_flat:        db ' lba=', 0
msg_attempt:     db ' try=', 0
msg_prompt:      db 13, 10, 'Press key to retry, Esc=reboot (auto 3s)...', 13, 10, 0

times 8*512 - ($ - $$) db 0
