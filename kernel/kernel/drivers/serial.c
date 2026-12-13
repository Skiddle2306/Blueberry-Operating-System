#include "kernel/serial.h"
#include "cpu.h"
#include <stddef.h>

#define EMPTY_TRANSMIT_BUFFER 0x20
#define SERIAL_DIVISOR 3
//115200/3 is 38400 baud
#define COM1 0x3F8
#define COM1_DATA (COM1+0)
//Data COM1_DATA
#define COM1_INTERRUPT (COM1+1)
//INTERRUPTs enable COM1+1
#define COM1_FIFO_CONTROL (COM1+2)
//fifo control COM1+2
#define COM1_LINE_CONTROL (COM1+3)
//line control COM1+3
#define COM1_MODEM_CONTROL (COM1+4)
//modem control COM1+4
#define COM1_LINE_STATUS (COM1+5)
//line status COM1+5

#define SERIAL_TEST_BYTE 0xAE

static int serial_ready=0;
int serial_init(void){
    outb(COM1_INTERRUPT, 0x00);              // Disable interrupts
    outb(COM1_LINE_CONTROL, 0x80);              // Enable DLAB (set baud divisor)
    outb(COM1_DATA, SERIAL_DIVISOR & 0xFF);    // Divisor low byte (e.g., 3 = 38400 baud, 12 = 9600)
    outb(COM1_INTERRUPT, (SERIAL_DIVISOR >> 8) & 0xFF); // Divisor high byte
    outb(COM1_LINE_CONTROL, 0x03);              // 8 bits, no parity, 1 stop bit (8N1), clear DLAB
    outb(COM1_FIFO_CONTROL, 0xC7);              // Enable FIFO, clear them, 14-byte threshold
    outb(COM1_MODEM_CONTROL, 0x0B);              // 1011 that is DTR(Data Terminal Ready) , RTS(Ready to send) and OUT2
    /*bit 0  DTR   – "I'm ready"
    bit 1  RTS   – "I want to send"
    bit 2  OUT1  – spare output pin, unused on PCs
    bit 3  OUT2  – on PCs: connects the UART's interrupt line to the PIC
    bit 4  LOOP  – loopback mode (see below)
    bits 5–7     – unused, leave 0*/

    //MCR ← 0x1E = 0001 1110 = RTS + OUT1 + OUT2 + LOOP. Loopback is on.
    outb(COM1_MODEM_CONTROL, 0x1E);
    //send test byte
    outb(COM1_DATA,SERIAL_TEST_BYTE);
    if(inb(COM1_DATA)!=SERIAL_TEST_BYTE){//only if no device is connected on the port properly
        return 1;
    }
    outb(COM1_MODEM_CONTROL, 0x0B);//Change it back to normal
    serial_ready=1;
    return 0;
}
void serial_putchar(char c){
    if(!serial_ready){
        return;
    }
    if(c=='\n'){
        serial_putchar('\r');
    }
    while((inb(COM1_LINE_STATUS) & EMPTY_TRANSMIT_BUFFER) ==0){}
    outb(COM1_DATA, c);
}
void serial_write(const char *s){
    for(size_t i=0;s[i]!='\0';i++){
        serial_putchar(s[i]);
    }
}
