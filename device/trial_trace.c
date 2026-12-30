// SPDX-License-Identifier: GPL-3.0-or-later
// A transient two-digit observation for a board without a connected UART.
// No variables, storage, input consumption or change to the caller's status.
#include "efi/firmware.h"
#include <Protocol/GraphicsOutput.h>

static BOOLEAN equal(const char *a,const char *b) {
    while (*a && *a==*b) { a++; b++; }
    return *a==*b;
}

static void display_status(UINTN code) {
    static const UINT8 glyphs[10][5]={
        {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
        {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7}
    };
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop=NULL;
    if (!gBS->Stall || gBS->LocateProtocol(&gEfiGraphicsOutputProtocolGuid,NULL,
            (VOID **)&gop)!=EFI_SUCCESS || !gop || !gop->Mode || !gop->Mode->Info || !gop->Blt) return;
    UINT32 w=gop->Mode->Info->HorizontalResolution,h=gop->Mode->Info->VerticalResolution;
    if (w<480 || h<480 || w>4096 || h>4096) return;
    UINTN scale=(w<h?w:h)/26, bw=9*scale,bh=7*scale;
    UINTN x=(w-bw)/2,y=(h-bh)/2,bytes=bw*bh*4;
    UINT32 *block=AllocatePool(bytes);
    if (!block) return;
    UINT32 *saved=AllocatePool(bytes);
    BOOLEAN restore=saved && gop->Blt(gop,(VOID *)saved,EfiBltVideoToBltBuffer,
                                       x,y,0,0,bw,bh,bw*4)==EFI_SUCCESS;
    for (UINTN j=0;j<bh;j++) {
        for (UINTN i=0;i<bw;i++) {
            UINTN a=i/scale,b=j/scale;
            UINTN digit=a<4?code/10:code%10;
            BOOLEAN lit=b>0 && b<6 && a>0 && a<8 && a!=4 &&
                (glyphs[digit][b-1] & (1U<<(3-(a%4))));
            block[j*bw+i]=lit?0xffffff:(code==20?0x006445:0x9b3f00);
        }
    }
    if (gop->Blt(gop,(VOID *)block,EfiBltBufferToVideo,0,0,x,y,bw,bh,bw*4)==EFI_SUCCESS) {
        gBS->Stall(code>=20?1600000:4200000);
        if (restore) gop->Blt(gop,(VOID *)saved,EfiBltBufferToVideo,0,0,x,y,bw,bh,bw*4);
        else {
            EFI_GRAPHICS_OUTPUT_BLT_PIXEL black={0};
            gop->Blt(gop,&black,EfiBltVideoFill,0,0,x,y,bw,bh,0);
        }
    }
    FreePool(saved);
    FreePool(block);
}

void board_trace(const char *name) {
    static BOOLEAN reported;
    static const struct { const char *marker; UINT8 code; } status[]={
        {"ENTRY_UNBOUND",1},{"PARENT_DENIED",2},{"SOURCE_DENIED",3},
        {"SLOT_UNKNOWN",4},{"KEY_PRIORITY",5},{"MODE_PRIORITY",6},
        {"UNRESOLVED",7},{"MENU_POLICY_DENIED",8},{"MENU_LOAD_ERROR",9},
        {"MENU_ERROR",10},{"SPECIAL_REQUEST",11},{"PENDING",12},{"SNAPSHOT",13},
        {"MENU_RETURNED",20},{"MENU_IDLE",21},
        {"TOUCH_SOURCE",30},{"TOUCH_LOAD",31},{"TOUCH_TYPE",32},{"TOUCH_REGION",33},
        {"TOUCH_HEADERS",34},{"TOUCH_MAPPING",35},{"TOUCH_SLOT",36},{"TOUCH_EVENT",37}
    };
    trace(name);
    if (reported) return;
    for (UINTN i=0;i<sizeof status/sizeof status[0];i++) {
        if (!equal(name,status[i].marker)) continue;
        reported=TRUE;
        display_status(status[i].code);
        return;
    }
}
