#include <stdint.h>
void kernel_main(uint32_t magic, uint32_t mbi_addr){
    (void)magic;
    (void)mbi_addr;
    while(1){
        __asm__ volatile ("hlt");
    }
}
