/* SPDX-License-Identifier: MIT */
#ifndef __TB323FU_ANDROID_TOUCH_H__
#define __TB323FU_ANDROID_TOUCH_H__

#include <stddef.h>
#include <libfdt.h>

/* Return 1 after one in-place cell update, 0 if already compatible, or a
 * negative libfdt error without changing the tree. */
int TB323FUAndroidTouchSpiApply(void *Fdt, size_t Available);

#endif
