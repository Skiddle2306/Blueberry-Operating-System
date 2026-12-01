#include <stdint.h>
#include "kernel/vga.h"

/*
 * vga_tests - visual tests for the VGA text driver (milestone 1.3).
 *
 * Runs, in order:
 *   1. Scroll test: 30 lines "Line A" .. "Line ^" (more than the 25 rows).
 *   2. Color test:  3 lines in different fg/bg colors.
 *   3. Wrap test:   one 100-char line of digits, must wrap onto a second row.
 *   4. A final "VGA tests done" marker (no trailing '\n').
 *
 * Total content = 36 rows (30 + 3 + 2 wrap rows + 1 marker row), the screen
 * holds 25, so the first 11 lines scroll away.
 *
 * Expected screen:
 *   - first visible line is "Line L"  (Line A .. Line K are gone)
 *   - last scroll line is "Line ^"    ('A' + 29)
 *   - three colored lines
 *   - "0123456789" x8 on one row, then "01234567890123456789" on the next
 *     (80 % 10 == 0, so the second row also starts with '0')
 *   - "VGA tests done" on the bottom row (row 24)
 *
 * GDB check after it runs: p vga_row -> 24, p vga_column -> 14
 */
static void vga_tests(void){
    /* 1. Scroll test */
    for(int i = 0; i < 30; i++){
        vga_write("Line ");
        vga_putchar('A' + i);
        vga_putchar('\n');
    }

    /* 2. Color test */
    vga_set_color(VGA_COLOR_LIGHT_RED, VGA_COLOR_BLACK);
    vga_write("Light red on black\n");
    vga_set_color(VGA_COLOR_LIGHT_GREEN, VGA_COLOR_BLUE);
    vga_write("Light green on blue\n");
    vga_set_color(VGA_COLOR_BLACK, VGA_COLOR_LIGHT_BROWN);
    vga_write("Black on yellow\n");

    /* 3. Wrap test: 100 chars, wraps after column 79 */
    for(int i = 0; i < 100; i++){
        vga_putchar('0' + (i % 10));
    }
    vga_putchar('\n');

    /* 4. Done marker */
    vga_write("VGA tests done");
}

void kernel_main(uint32_t magic, uint32_t mbi_addr){
    (void)magic;
    (void)mbi_addr;
    vga_init();
    vga_set_color(VGA_COLOR_LIGHT_RED, VGA_COLOR_BLACK);
    vga_write("Light red on black\n");
    vga_set_color(VGA_COLOR_LIGHT_GREEN, VGA_COLOR_BLUE);
    vga_write("Light green on blue\n");
    vga_set_color(VGA_COLOR_BLACK, VGA_COLOR_LIGHT_BROWN);
    vga_write("Black on yellow\n");
ush
    while(1){
        __asm__ volatile ("hlt");
    }
}
