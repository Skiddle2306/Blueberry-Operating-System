#include "kernel/string.h"
#include <stddef.h>

void *memset(void *dst, int c, size_t n){
    unsigned char *ptr=(unsigned char *)dst;
    unsigned char val= (unsigned char)c;
    for(size_t i=0;i<n;i++){
        ptr[i]=val;
    }
    return dst;
}

void *memcpy(void *restrict dst, const void *restrict src, size_t n){
    const unsigned char *srcPtr=(const unsigned char *)src;
    unsigned char *dstPtr=(unsigned char *)dst;
    for(size_t i=0;i<n;i++){
        dstPtr[i]=srcPtr[i];
    }
    return dst;
}

void *memmove(void *dst, const void *src, size_t n){
    const unsigned char *s=(const unsigned char *)src;
    unsigned char *d=(unsigned char *)dst;
    if(s == d){
        return dst;
    }
    if (d < s) {
        // Destination is before source: safe to copy forward
        for (size_t i = 0; i < n; i++) {
            d[i] = s[i];
        }
    } else {
        // Destination is after source: copy backward to avoid overwriting unread source bytes
        for (size_t i = n; i > 0; i--) {
            d[i - 1] = s[i - 1];
        }
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n){
    // unsigned char: on i686 plain char is signed, so 0xFF would compare as -1
    const unsigned char *pa=(const unsigned char *)a;
    const unsigned char *pb=(const unsigned char *)b;
    for(size_t i=0;i<n;i++){
        if(pa[i]!=pb[i]){
            return pa[i]-pb[i];   // both promoted to int, so the sign is correct
        }
    }
    return 0;
}

size_t strlen(const char *s){
    size_t len=0;
    while(s[len]!='\0'){
        len++;
    }
    return len;
}
