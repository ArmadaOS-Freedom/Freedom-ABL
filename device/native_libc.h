// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>
#include <string.h>

void *memmove(void *,const void *,size_t);
int memcmp(const void *,const void *,size_t);
// The original disk binding only formats the unsigned deployment serial.
static inline int fabl_format_serial(char *out,size_t cap,const char *fmt,unsigned long value) {
    if (!out || !fmt || fmt[0]!='%' || fmt[1]!='l' || fmt[2]!='u' || fmt[3]) return -1;
    char digits[3*sizeof(value)+1];
    unsigned n=0;
    do {digits[n++]='0'+value%10;value/=10;} while (value);
    if (n>=cap) return -1;
    for (unsigned i=0;i<n;i++) out[i]=digits[n-1-i];
    out[n]=0;
    return (int)n;
}
#define snprintf fabl_format_serial

static inline void *memchr(const void *src,int byte,size_t n) {
    const uint8_t *p=src;
    for (size_t i=0;i<n;i++) if (p[i]==(uint8_t)byte) return (void *)(p+i);
    return NULL;
}
static inline size_t strnlen(const char *s,size_t n) {
    size_t i=0;
    while (i<n && s[i]) i++;
    return i;
}
static inline char *strrchr(const char *s,int c) {
    const char *last=NULL;
    do {if (*s==(char)c) last=s;} while (*s++);
    return (char *)last;
}
static inline int strncmp(const char *a,const char *b,size_t n) {
    for (size_t i=0;i<n;i++) {
        if (a[i]!=b[i]) return (uint8_t)a[i]-(uint8_t)b[i];
        if (!a[i]) break;
    }
    return 0;
}
static inline int strcmp(const char *a,const char *b) {
    return strncmp(a,b,SIZE_MAX);
}
