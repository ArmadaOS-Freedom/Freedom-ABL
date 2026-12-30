// SPDX-License-Identifier: GPL-3.0-or-later
// One volatile board driver. An EFI application is unloaded on return and
// cannot safely own the final hardware fixup notification.
#include "efi/android_efi.h"
#include "bindings.h"
#include "touch_fixup.h"

static AndroidWindow active;
static EFI_EVENT ready;
static BOOLEAN seen;

static VOID EFIAPI finish_touch(EFI_EVENT event, VOID *context) {
    if (event!=ready || context!=&active || seen) return;
    seen=TRUE;
    touch_apply((VOID *)(UINTN)active.tree,TB_DT_WINDOW,&active);
}

// The DXE memory map describes allocator capabilities, not the identity
// of the dedicated HLOS buffer. Require XBL's named Kernel region, the
// two LinuxLoader variables and the measured TB323FU region to agree.
#include <Guid/HobList.h>
#include <Pi/PiBootMode.h>
#include <Pi/PiHob.h>
#include "xbl_read.inc"

static BOOLEAN normal_memory(UINT64 base,UINT64 len,const AndroidWindow *w) {
    UINT64 physical=0,bytes=0;
    if (!XblConfigRegion("Kernel",&physical,&bytes)) {
        trace("TOUCH_NO_XBL_REGION");return FALSE;
    }
    if (base!=physical || len!=bytes || base!=0xc7800000ULL || len!=0x10000000ULL ||
        w->tree<base || w->end!=base+len || w->tree+TB_DT_WINDOW+TB_PAGE!=w->initrd ||
        w->initrd>=w->end) {
        trace("TOUCH_XBL_MISMATCH");return FALSE;
    }
    trace("TOUCH_KERNEL_REGION_CONFIRMED");
    return TRUE;
}

static BOOLEAN first_page(const Binding *part, EFI_HANDLE boot, UINT8 *page) {
    EFI_HANDLE h=metadata_volume(part,NULL);
    if (!h || !same_disk(h,boot)) return FALSE;
    EFI_BLOCK_IO_PROTOCOL *io=GetProtocol(h,&gEfiBlockIoProtocolGuid);
    if (!io || !io->Media || !io->ReadBlocks || !io->Media->MediaPresent ||
        io->Media->BlockSize!=TB_PAGE || io->Media->RemovableMedia ||
        !io->Media->LogicalPartition || io->Media->IoAlign>TB_PAGE ||
        (io->Media->IoAlign & (io->Media->IoAlign-1))) return FALSE;
    UINT32 id=io->Media->MediaId;
    return io->ReadBlocks(io,id,0,TB_PAGE,page)==EFI_SUCCESS && io->Media->MediaId==id;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    if (!image || !st || !st->BootServices || !st->RuntimeServices || ready) return EFI_UNSUPPORTED;
    UefiInit(image,st);
    EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    if (!li || !li->ParentHandle || li->SystemTable!=st || li->ImageCodeType!=EfiBootServicesCode ||
        !li->LoadOptions || li->LoadOptionsSize!=sizeof(EFI_HANDLE)) return EFI_UNSUPPORTED;
    EFI_HANDLE origin;
    CopyMem(&origin,li->LoadOptions,sizeof origin);
    li->LoadOptions=NULL;
    li->LoadOptionsSize=0;
    UINT64 flags=0;
    EFI_HANDLE src=metadata_volume(&part_efisp,NULL);
    EFI_HANDLE boot=metadata_volume(&part_boot_a,&flags);
    if (!src || src!=origin || !boot || !same_disk(src,boot) ||
        !((flags>>48)&4) || ((flags>>48)&128)) return EFI_NO_MEDIA;
    EFI_GUID token={0x882f8c2b,0x9646,0x435f,{0x8d,0xe5,0xf2,0x08,0xff,0x80,0xc1,0xbd}};
    UINT64 base=0,len=0;
    UINTN n=8;
    if (!gRT->GetVariable || gRT->GetVariable(L"KernelBaseAddr",&token,NULL,&n,&base) ||
        n!=8 || gRT->GetVariable(L"KernelSize",&token,NULL,&n,&len) || n!=8) return EFI_NOT_FOUND;
    EFI_PHYSICAL_ADDRESS a=0;
    if (gBS->AllocatePages(AllocateAnyPages,EfiLoaderData,2,&a)) return EFI_OUT_OF_RESOURCES;
    UINT8 *p=(UINT8 *)(UINTN)a;
    BOOLEAN ok=first_page(&part_init_boot_a,boot,p) &&
               first_page(&part_vendor_boot_a,boot,p+TB_PAGE) &&
               touch_window(base,len,p,p+TB_PAGE,&active);
    ZeroMem(p,2*TB_PAGE);
    if (gBS->FreePages(a,2) || !ok) return EFI_BAD_BUFFER_SIZE;
    if (!normal_memory(base,len,&active)) return EFI_ACCESS_DENIED;
    return gBS->CreateEvent(EVT_SIGNAL_EXIT_BOOT_SERVICES,TPL_NOTIFY,finish_touch,&active,&ready);
}
