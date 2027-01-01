#!/bin/bash
set -euo pipefail
cat > /tmp/fdt_test_env.h <<'END_ENV'
#define _LIBFDT_ENV_H
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#define MAX_UINT32 UINT32_MAX
typedef uint32_t UINT32;
#include <string.h>
#include <stdlib.h>
typedef uint16_t fdt16_t;
typedef uint32_t fdt32_t;
typedef uint64_t fdt64_t;
#define fdt16_to_cpu(x) __builtin_bswap16(x)
#define fdt32_to_cpu(x) __builtin_bswap32(x)
#define fdt64_to_cpu(x) __builtin_bswap64(x)
#define cpu_to_fdt16(x) fdt16_to_cpu(x)
#define cpu_to_fdt32(x) fdt32_to_cpu(x)
#define cpu_to_fdt64(x) fdt64_to_cpu(x)
END_ENV
cc -std=gnu11 -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -no-pie -fno-sanitize-recover=all \
   -include /tmp/fdt_test_env.h -I"$EDK"/EmbeddedPkg/Include -I/device /check/test_touch.c /device/touch_fixup.c \
   "$EDK"/EmbeddedPkg/Library/FdtLib/{fdt,fdt_ro,fdt_rw,fdt_sw,fdt_wip,fdt_empty_tree}.c -o /tmp/check-touch
/tmp/check-touch
