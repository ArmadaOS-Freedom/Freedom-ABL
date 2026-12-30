/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "Gfx/Shape.c"

void release_shapes(void) {
    ShapesReset();
    VecFree(&mCache);
}
