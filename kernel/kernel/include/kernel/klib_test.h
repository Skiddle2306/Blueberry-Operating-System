#ifndef KERNEL_KLIB_TEST_H
#define KERNEL_KLIB_TEST_H

/* Boot-time self-test for kernel/string.h. Prints PASS/FAIL lines on serial.
 * Returns the number of failed checks (0 = all passed). */
int klib_selftest(void);

#endif
