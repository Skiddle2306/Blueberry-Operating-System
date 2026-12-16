#include "kernel/kprintf.h"
#include "kernel/serial.h"
#include "kernel/vga.h"
#include "kernel/string.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Every character kprintf prints goes through here.
 * serial_putchar already turns '\n' into "\r\n", vga_putchar handles '\n' itself. */
static void kputc(const char c){
    vga_putchar(c);
    serial_putchar(c);
}

static void kputs(const char *s){
    for(size_t i=0;s[i]!='\0';i++){
        kputc(s[i]);
    }
}

/* Print `count` copies of `c` (count <= 0 prints nothing). */
static void kpad(char c, int count){
    for(int i=0;i<count;i++){
        kputc(c);
    }
}

/* Print an unsigned value in `base`, padded to at least `width` characters.
 *   pad      ' ' or '0'
 *   left     '-' flag: pad with spaces on the right instead
 *   negative print a '-' in front (value is the magnitude) */
static void printnum(uint32_t value, unsigned base, int width, char pad, bool left, bool negative){
    static const char digits[]="0123456789abcdef";
    char buf[32];   /* worst case: 32 binary digits */
    int len=0;

    /* Digits come out least significant first: 42 -> "24".
     * do-while so that 0 still produces one '0'. */
    do{
        buf[len++]=digits[value%base];
        value/=base;
    }while(value!=0);

    int total=len+(negative?1:0);
    int padding=width-total;            /* width is a minimum; may be <= 0 */

    if(left){
        /* C ignores the '0' flag together with '-': always pad with spaces. */
        if(negative) kputc('-');
        for(int i=len-1;i>=0;i--) kputc(buf[i]);
        kpad(' ', padding);
    }else if(pad=='0'){
        /* Sign goes BEFORE the zeros: -0042 */
        if(negative) kputc('-');
        kpad('0', padding);
        for(int i=len-1;i>=0;i--) kputc(buf[i]);
    }else{
        /* Sign goes AFTER the spaces:   -42 */
        kpad(' ', padding);
        if(negative) kputc('-');
        for(int i=len-1;i>=0;i--) kputc(buf[i]);
    }
}

/* Print a string padded to at least `width` characters (used by %s and %c). */
static void printstr(const char *s, int width, bool left){
    int padding=width-(int)strlen(s);
    if(!left) kpad(' ', padding);
    kputs(s);
    if(left) kpad(' ', padding);
}

void kvprintf(const char *fmt, va_list args){
    for(size_t i=0;fmt[i]!='\0';i++){
        if(fmt[i]!='%'){
            kputc(fmt[i]);
            continue;
        }
        i++;    /* skip the '%' */

        /* 1. Flags: any mix of '0' and '-' */
        char pad=' ';
        bool left=false;
        while(fmt[i]=='0' || fmt[i]=='-'){
            if(fmt[i]=='0') pad='0';
            else            left=true;
            i++;
        }

        /* 2. Width: a decimal number */
        int width=0;
        while(fmt[i]>='0' && fmt[i]<='9'){
            width=width*10+(fmt[i]-'0');
            i++;
        }

        /* 3. Conversion character */
        switch(fmt[i]){
            case 'd': {
                int v=va_arg(args, int);
                if(v<0){
                    /* 0u - v instead of -v: -INT_MIN does not fit in an int */
                    printnum(0u-(uint32_t)v, 10, width, pad, left, true);
                }else{
                    printnum((uint32_t)v, 10, width, pad, left, false);
                }
                break;
            }
            case 'u':
                printnum(va_arg(args, unsigned int), 10, width, pad, left, false);
                break;
            case 'x':
                printnum(va_arg(args, unsigned int), 16, width, pad, left, false);
                break;
            case 'p':
                /* Always 0x + 8 hex digits; user width/flags are ignored. */
                kputs("0x");
                printnum((uint32_t)(uintptr_t)va_arg(args, void *), 16, 8, '0', false, false);
                break;
            case 's': {
                const char *s=va_arg(args, const char *);
                printstr(s?s:"(null)", width, left);
                break;
            }
            case 'c': {
                /* char is promoted to int when passed through '...' */
                char str[2]={(char)va_arg(args, int), '\0'};
                printstr(str, width, left);
                break;
            }
            case '%':
                kputc('%');
                break;
            case '\0':
                /* Format ended right after '%': stop, don't read past the end. */
                return;
            default:
                /* Unknown conversion: print it as it was written. */
                kputc('%');
                kputc(fmt[i]);
                break;
        }
    }
}

void kprintf(const char *fmt, ...){
    va_list args;
    va_start(args, fmt);
    kvprintf(fmt, args);
    va_end(args);
}
