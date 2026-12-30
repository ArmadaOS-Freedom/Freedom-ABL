/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "Gfx/Icons.c"

void release_icons(void) {
    IconsReset();
    VecFree(&mCache);
}
