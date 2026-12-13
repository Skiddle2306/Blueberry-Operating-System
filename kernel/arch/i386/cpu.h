#ifndef CPU_H
#define CPU_H
#include<stdint.h>
static inline void outb(uint16_t port, uint8_t val){
    //a is to put it into the A register and d for the D register
    // N is a constraint which tells the compiler it can embed the port directly as a constant
    __asm __volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t inb(uint16_t port){
    uint8_t res;
    __asm __volatile("inb %1, %0" :  "=a"(res) :   "Nd"(port));
    return res;
}

#endif
