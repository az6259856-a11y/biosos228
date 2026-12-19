/* linker_lld.ld — скрипт компоновки ядра для ld.lld (LLVM)
 * Отличается от linker.ld только отсутствием OUTPUT_FORMAT(binary):
 * lld не понимает имя формата "binary" и требует --oformat binary
 * в командной строке. Базовый адрес ДОЛЖЕН совпадать с KERNEL_ADDR
 * в stage2.asm (0x10000).
 */

ENTRY(_start)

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
     * Ядро само обнуляет BSS в _start (__bss_start..__bss_end). */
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
