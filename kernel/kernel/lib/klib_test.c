#include <stddef.h>
#include "kernel/klib_test.h"
#include "kernel/string.h"
#include "kernel/serial.h"
#include "kernel/vga.h"
#include "kernel/kprintf.h"

/* Number of checks run, and how many failed, in this run. */
static int checks;
static int failures;

/* Report one check. Deliberately serial-only (serial_write, not kprintf),
 * so 25 PASS lines don't fill the 25-line VGA screen. */
static void check(const char *name, int condition){
    checks++;
    if(condition){
        serial_write("PASS ");
    }else{
        serial_write("FAIL ");
        failures++;
    }
    serial_write(name);
    serial_write("\n");
}

/* Is every byte of buf[from..to) equal to val? */
static int all_bytes(const unsigned char *buf, size_t from, size_t to, unsigned char val){
    for(size_t i=from;i<to;i++){
        if(buf[i]!=val){
            return 0;
        }
    }
    return 1;
}

static void test_memset(void){
    unsigned char buf[16];

    void *ret=memset(buf, 0xAA, sizeof buf);
    check("memset fills every byte", all_bytes(buf, 0, 16, 0xAA));
    check("memset returns dst", ret==buf);

    memset(buf, 0x1FF, sizeof buf);
    check("memset uses only the low byte of c", all_bytes(buf, 0, 16, 0xFF));

    memset(buf, 0x00, sizeof buf);
    memset(buf+4, 0x55, 8);
    check("memset writes the middle range",  all_bytes(buf, 4, 12, 0x55));
    check("memset does not write before dst", all_bytes(buf, 0, 4, 0x00));
    check("memset does not write past n",    all_bytes(buf, 12, 16, 0x00));
}

static void test_memcpy(void){
    char dst[8];

    memset(dst, 0, sizeof dst);
    void *ret=memcpy(dst, "hello", 6);           /* 6 = 5 letters + '\0' */
    check("memcpy copies bytes", memcmp(dst, "hello", 6)==0);
    check("memcpy returns dst", ret==dst);
    check("memcpy does not write past n", dst[6]==0 && dst[7]==0);

    memset(dst, 'z', sizeof dst);
    memcpy(dst, "hello", 0);
    check("memcpy with n=0 copies nothing", all_bytes((unsigned char *)dst, 0, 8, 'z'));
}

static void test_memmove(void){
    char m[10];

    /* Destination ahead of source: must copy back to front. */
    memcpy(m, "123456789", 10);
    void *ret=memmove(m+2, m, 5);
    check("memmove forward overlap (dst > src)", memcmp(m, "121234589", 10)==0);
    check("memmove returns dst", ret==m+2);

    /* Destination behind source: must copy front to back. */
    memcpy(m, "123456789", 10);
    memmove(m, m+2, 5);
    check("memmove backward overlap (dst < src)", memcmp(m, "345676789", 10)==0);

    memcpy(m, "123456789", 10);
    memmove(m, m, 9);
    check("memmove same pointer is a no-op", memcmp(m, "123456789", 10)==0);

    char a[6]="abcde";
    char b[6]="-----";
    memmove(b, a, 6);
    check("memmove without overlap", memcmp(b, "abcde", 6)==0);
}

static void test_memcmp(void){
    check("memcmp equal is 0",        memcmp("abc", "abc", 3)==0);
    check("memcmp less is negative",  memcmp("abc", "abd", 3)<0);
    check("memcmp greater is positive", memcmp("abd", "abc", 3)>0);
    check("memcmp ignores bytes after n", memcmp("abcX", "abcY", 3)==0);
    check("memcmp with n=0 is 0",     memcmp("a", "b", 0)==0);

    /* 0xFF must be GREATER than 0x01. With plain (signed) char it would be -1. */
    unsigned char hi[1]={0xFF};
    unsigned char lo[1]={0x01};
    check("memcmp compares bytes as unsigned", memcmp(hi, lo, 1)>0);
}

static void test_strlen(void){
    check("strlen of empty string is 0", strlen("")==0);
    check("strlen of \"a\" is 1",        strlen("a")==1);
    check("strlen of \"hello\" is 5",    strlen("hello")==5);

    char s[8]="ab\0cd";
    check("strlen stops at the first NUL", strlen(s)==2);
}

int klib_selftest(void){
    checks=0;
    failures=0;
    serial_write("klib: self-test start\n");

    test_memset();
    test_memcpy();
    test_memmove();
    test_memcmp();
    test_strlen();

    /* Summary goes to VGA and serial. */
    if(failures==0){
        kprintf("klib: all %d tests passed\n", checks);
    }else{
        /* White on red, so a failure can't go unnoticed. */
        vga_set_color(VGA_COLOR_WHITE, VGA_COLOR_RED);
        kprintf("klib: %d of %d tests FAILED (see serial)\n", failures, checks);
        vga_set_color(VGA_COLOR_LIGHT_GREY, VGA_COLOR_BLACK);
    }
    return failures;
}
