// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
#include <stddef.h>

#define TB_PAGE 4096u
#define TB_DT_WINDOW (2u*1024*1024)
typedef struct {
    uint64_t tree, initrd, end;
} AndroidWindow;

// The normal A-slot profile on the verified 2.0.11.043 LinuxLoader.
int touch_window(uint64_t base, uint64_t length, const uint8_t *init,
                 const uint8_t *vendor, AndroidWindow *result);
// Return 1 for an in-place frequency update, 0 if already correct, -1 to abstain.
int touch_apply(void *dt, size_t capacity, const AndroidWindow *window);
