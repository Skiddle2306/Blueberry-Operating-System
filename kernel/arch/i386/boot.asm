section .data

section .bss
    align 16
    stack_bottom:
        resb 16384     ;;reserver 16Kib for stack
    stack_top:

section .multiboot
align 4
    MAGIC    equ 0x1BADB002
    FLAGS    equ (1 << 0) | (1 << 1)        ; Align modules on page boundaries + provide memory map
    CHECKSUM equ -(MAGIC + FLAGS)          ; Must sum to 0 (mod 2^32) with MAGIC and FLAGS

    dd MAGIC
    dd FLAGS
    dd CHECKSUM


section .text
    global _start
    extern kernel_main

_start:
    mov esp,stack_top  ;Create a 16kib stack
    push ebx           ;pass multiboot header argument as an argument 
    push eax           ;pass magic number
    call kernel_main   ;the kernel in c

.hang:
    cli
    hlt
    jmp .hang
    ;
    ;
