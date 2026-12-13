#include <stdint.h>
#include<stddef.h>
#include "kernel/vga.h"
#include "cpu.h"
#define VGA_WIDTH 80
#define VGA_HEIGHT 25
#define VGA_MEMORY 0xB8000

// CRT Controller: index/data port pair. Write a register number to the
// index port, then that register's value to the data port.
#define VGA_CRTC_INDEX  0x3D4
#define VGA_CRTC_DATA   0x3D5
#define VGA_CURSOR_HIGH 0x0E   // cursor position, high byte
#define VGA_CURSOR_LOW  0x0F   // cursor position, low byte
static volatile  uint16_t* const vga_buffer=(volatile uint16_t*)VGA_MEMORY;
static uint8_t vga_color;
static size_t vga_row=0;
static size_t vga_column=0;
static inline uint8_t vga_make_color(uint8_t fg, uint8_t bg){
    return fg | (bg << 4);
}
static inline uint16_t vga_make_entry(uint8_t c, uint8_t color){
    return c| (color << 8);
}

//x is row and y is column
static void vga_put_at(uint8_t c, uint8_t color, size_t x,size_t y){
    size_t index=x*VGA_WIDTH + y;
    vga_buffer[index]=vga_make_entry(c, color);
}
static void vga_scroll(void){
    //copy each row from 1 to 24 to 0 to 23
    for(size_t i=1;i<VGA_HEIGHT;i++){
        for(size_t j=0;j<VGA_WIDTH;j++){
            vga_buffer[(i-1)*VGA_WIDTH+j]=vga_buffer[i*VGA_WIDTH+j];
        }
    }
    //fill row 24 with blank spaces and the same color
    for(size_t j=0;j<VGA_WIDTH;j++){
        vga_put_at(' ',vga_color , VGA_HEIGHT-1,j);
    }
    vga_row=VGA_HEIGHT-1;
}
static void vga_newline(void){
    vga_row+=1;
    vga_column=0;
    if(vga_row==VGA_HEIGHT){
        vga_scroll();
    }
}

// Move the blinking hardware cursor to (vga_row, vga_column).
// The position is a cell index (0..1999), split across two 8-bit registers.
static void vga_update_cursor(void){
    uint16_t pos = vga_row * VGA_WIDTH + vga_column;
    outb(VGA_CRTC_INDEX, VGA_CURSOR_LOW);
    outb(VGA_CRTC_DATA, pos & 0xFF);
    outb(VGA_CRTC_INDEX, VGA_CURSOR_HIGH);
    outb(VGA_CRTC_DATA, (pos >> 8) & 0xFF);
}

void vga_init(void){
    vga_row=0;
    vga_column=0;
    vga_color=vga_make_color(VGA_COLOR_LIGHT_GREY, VGA_COLOR_BLACK);
    for(size_t i=0;i<VGA_HEIGHT;i++){
        for(size_t j=0;j<VGA_WIDTH;j++){
            vga_put_at(' ', vga_color, i, j);
        }
    }
    vga_update_cursor();
}

void vga_set_color(enum vga_color fg, enum vga_color bg){
    vga_color=vga_make_color(fg, bg);
}
void vga_putchar(char c){
    if(c=='\n'){
        vga_newline();
        vga_update_cursor();
        return;
    }
    vga_put_at(c, vga_color, vga_row, vga_column);
    vga_column++;
    if(vga_column==VGA_WIDTH){
        vga_newline();
    }
    vga_update_cursor();
}

void vga_write(const char *s){
    size_t i=0;
    while(s[i]!='\0'){
        vga_putchar(s[i]);
        i++;
    }
}
