#include <stdint.h>
#include "kernel/serial.h"
#include "kernel/vga.h"

void kernel_main(uint32_t magic, uint32_t mbi_addr){
    (void)magic;
    (void)mbi_addr;
    vga_init();
    if(!serial_init()){
        serial_write("Hello from COM1\n");
    }else {
        vga_write("COM1 Failure");
    }
    vga_write("hello\n");
    
    vga_write("hello Again");
    while(1){
        __asm__ volatile ("hlt");
    }

}
