/* Where the CPU starts executing: the label in boot.asm */
ENTRY(_start)

SECTIONS
{
    /* GRUB loads us at 1 MiB (everything below is BIOS/VGA territory) */
    . = 1M;

    /* Code. The Multiboot header goes FIRST so GRUB finds it in the first 8 KiB */
    .text ALIGN(4K) : {
        KEEP(*(.multiboot))
        *(.text .text.*)
    }

    /* Read-only data: string literals, const tables */
    .rodata ALIGN(4K) : {
        *(.rodata .rodata.*)
    }

    /* Initialized read-write data: globals with a starting value */
    .data ALIGN(4K) : {
        *(.data .data.*)
    }

    /* Zero-initialized data: uninitialized globals, and our 16 KiB stack */
    .bss ALIGN(4K) : {
        *(COMMON)
        *(.bss .bss.*)
    }
}
