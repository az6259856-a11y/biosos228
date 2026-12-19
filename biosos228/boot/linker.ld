/* linker.ld — скрипт компоновки ядра
 * Ядро линкуется как FLAT BINARY (ld -T linker.ld --oformat binary)
 * и stage2.asm загружает его по линейному адресу 0x10000.
 * Поэтому база здесь и KERNEL_ADDR в stage2.asm ДОЛЖНЫ совпадать.
 */

ENTRY(_start)

OUTPUT_FORMAT(binary)
OUTPUT_ARCH(i386)

SECTIONS
{
    /* 0x10000 == 64 КБ, сразу за областью stage2 (0x8000..0xC000) */
    . = 0x10000;

    __kernel_start = .;

    .text ALIGN(4096) :
    {
        /* Точка входа всегда первая, независимо от порядка .o файлов */
        KEEP(*(.text.entry))
        *(.text)
        *(.text.*)
    }

    .rodata ALIGN(4096) :
    {
        *(.rodata)
        *(.rodata.*)
    }

    .data ALIGN(4096) :
    {
        *(.data)
        *(.data.*)
    }

    /* NOLOAD: бинарник не раздувается нулями, адреса BSS корректны.
     * ВАЖНО: ядро должно само обнулить BSS перед использованием
     * (в _start пройтись от __bss_start до __bss_end). */
    .bss ALIGN(4096) (NOLOAD) :
    {
        __bss_start = .;
        *(COMMON)
        *(.bss)
        *(.bss.*)
        __bss_end = .;
    }

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }

    __kernel_end = .;
}
