/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Keep all caches local to this EFI application. The pinned upstream font
 * code has no public destructor; free its allocations before returning. */
#include "Gfx/Font.c"

void release_faces(void) {
    for (UINTN i=0;i<mFontCount;i++) {
        for (UINTN j=0;j<mFaceCount;j++) {
            FONT_GLYPH *g=mFonts[i].Glyphs[j];
            if (!g) continue;
            for (UINTN k=0;k<mFaces[j].Chars;k++) FreePool(g[k].Mask);
            FreePool(g);
        }
    }
    ZeroMem(mFonts,sizeof mFonts);
    ZeroMem(mFaces,sizeof mFaces);
    mFontCount=mFaceCount=0;
}
