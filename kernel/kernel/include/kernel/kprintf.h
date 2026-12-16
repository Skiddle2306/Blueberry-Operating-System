#ifndef KPRINTF_H
#define KPRINTF_H
#include <stdarg.h>
#include<stddef.h>

/* format(printf, 1, 2): argument 1 is a printf-style format, the values start at
 * argument 2. GCC then warns about mismatches like kprintf("%s", 42). */
void kprintf(const char *fmt,...) __attribute__((format(printf, 1, 2)));
void kvprintf(const char *fmt,va_list ap);
#endif
