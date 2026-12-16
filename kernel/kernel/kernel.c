#include <stdint.h>
#include "kernel/serial.h"
#include "kernel/vga.h"
#include "kernel/klib_test.h"
#include "kernel/kprintf.h"

void kernel_main(uint32_t magic, uint32_t mbi_addr){
    vga_init();
    if(serial_init()!=0){
        /* kprintf still works: serial_putchar returns early when COM1 is missing,
         * so this only reaches the VGA screen. */
        kprintf("COM1 failure: serial output disabled\n");
    }

    kprintf("Blueberry OS booting\n");
    kprintf("multiboot magic = %p, info struct at %p\n", (void *)magic, (void *)mbi_addr);

    klib_selftest();

    while(1){
        __asm__ volatile ("hlt");
    }
}
