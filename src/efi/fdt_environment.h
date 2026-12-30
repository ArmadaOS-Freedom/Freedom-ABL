#ifndef _LIBFDT_ENV_H
#define _LIBFDT_ENV_H

#include <stdbool.h>
#include <stdint.h>
#include "Base/Memory.h"
#include "Base/Text.h"

typedef uint16_t fdt16_t;
typedef uint32_t fdt32_t;
typedef uint64_t fdt64_t;

#define fdt16_to_cpu(x) __builtin_bswap16(x)
#define fdt32_to_cpu(x) __builtin_bswap32(x)
#define fdt64_to_cpu(x) __builtin_bswap64(x)
#define cpu_to_fdt16(x) fdt16_to_cpu(x)
#define cpu_to_fdt32(x) fdt32_to_cpu(x)
#define cpu_to_fdt64(x) fdt64_to_cpu(x)

#define memcpy(d,s,n) CopyMem(d,s,n)
#define memmove(d,s,n) CopyMem(d,s,n)
#define memcmp(a,b,n) CompareMem(a,b,n)
#define memset(d,c,n) SetMem(d,n,c)
#define strlen(s) AsciiStrLen(s)

static inline void *memchr(const void *buffer,int value,size_t length) {
    const uint8_t *data=buffer;
    for (size_t i=0;i<length;i++)
        if (data[i]==(uint8_t)value) return (void *)(data+i);
    return NULL;
}

static inline size_t strnlen(const char *text,size_t capacity) {
    size_t length=0;
    while (length<capacity && text[length]) length++;
    return length;
}

#endif
