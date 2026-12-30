// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "load_stats.h"
#ifdef FABL_TB323FU_DEFER_LOG
#include "deferred_efi.h"
#endif

// Only the signed #13 profile has this flat PE layout. Its two sections
// occupy the same offsets in the file and memory, with no relocation entries.
// The build validates that invariant. Firmware may fill in OptionalHeader.ImageBase.
static BOOLEAN loaded_kernel_matches(const EFI_LOADED_IMAGE_PROTOCOL *li,
                                     const OABL_BUFFER *verified) {
    if (!li->ImageBase || verified->Len!=78612992u || li->ImageSize<0x4bd0000u ||
        (UINTN)li->ImageBase>(~(UINTN)0)-0x4bd0000u) return FALSE;
    const UINT8 *base=li->ImageBase;
    UINT64 image_base;
    CopyMem(&image_base,base+112,sizeof image_base);
    return (!image_base || image_base==(UINTN)base) &&
        !CompareMem(base,verified->Data,112) &&
        !CompareMem(base+120,verified->Data+120,verified->Len-120);
}

// The disk was matched against the internal GPT, UUID and release before this
// call. Resolve the complete path to that exact SimpleFS instance. No alternate
// handle, LoadFile provider, retry or direct execution on a firmware error.
static EFI_STATUS boot_checked_path(EFI_HANDLE disk,EFI_BLOCK_IO_PROTOCOL *io,UINT32 id,
                                    const char *path,const OABL_BUFFER *bytes,EFI_HANDLE *out,
                                    LoadObserver *observer,LoadStats *stats) {
    EFI_STATUS rc=EFI_NO_MEDIA;
    EFI_HANDLE found=NULL,image=NULL;
    OABL_BUFFER node={0},full={0};
    UINTN prefix=0;
    const UINT8 *dp=GetProtocol(disk,&gEfiDevicePathProtocolGuid);
    VOID *fs=GetProtocol(disk,&gEfiSimpleFileSystemProtocolGuid);
    *out=NULL;
    trace("FILE_EXACT");
    if (!dp || !fs || !io || !io->Media || !io->Media->MediaPresent ||
        io->Media->RemovableMedia || !io->Media->LogicalPartition || io->Media->MediaId!=id ||
        !path || path[0]!='\\' || !bytes || !bytes->Data || bytes->Len!=78612992u) return rc;
    for (;;) {
        if (prefix>4092) return rc;
        UINTN n=dp[prefix+2]+256u*dp[prefix+3];
        if (n<4 || n>4096-prefix) return rc;
        if (dp[prefix]==END_DEVICE_PATH_TYPE) {
            if (!prefix || n!=4 || dp[prefix+1]!=END_ENTIRE_DEVICE_PATH_SUBTYPE) return rc;
            break;
        }
        prefix+=n;
    }
    if (!UefiFilePathNode(path,&node) || node.Len<8 || node.Len>4096-prefix ||
        !UefiJoin((OABL_BYTES[]){{dp,prefix+4},BufferBytes(&node)},2,&full) ||
        full.Len!=prefix+node.Len+4 || CompareMem(dp,full.Data,prefix) ||
        CompareMem(full.Data+prefix,node.Data,node.Len)) goto done;
    EFI_DEVICE_PATH_PROTOCOL *rest=(EFI_DEVICE_PATH_PROTOCOL *)full.Data;
    if (gBS->LocateDevicePath(&gEfiSimpleFileSystemProtocolGuid,&rest,&found)!=EFI_SUCCESS ||
        found!=disk || (UINT8 *)rest!=full.Data+prefix ||
        GetProtocol(found,&gEfiSimpleFileSystemProtocolGuid)!=fs) goto done;

    // Ask firmware for this exact file on the verified SimpleFS volume.
    // Keep the signed reference bytes for the independent check below.
    // ImageHandle is OUT only. Distinguish a firmware write of NULL from
    // an untouched slot. The local token must never reach an EFI handle API.
    UINT8 untouched=0;
    image=(EFI_HANDLE)&untouched;
    trace("BLS_LOAD");
#ifdef FABL_TB323FU_DEFER_LOG
    deferred_result="not_applicable";
    DeferredView before=deferred_view(&full);
#endif
    if (observer) observer->begin();
    rc=gBS->LoadImage(FALSE,gImageHandle,(EFI_DEVICE_PATH_PROTOCOL *)full.Data,
                      NULL,0,&image);
    BOOLEAN not_written=(image==(EFI_HANDLE)&untouched);
    if (not_written) image=NULL;
    BOOLEAN observer_ok=!observer || observer->end(stats);
    if (rc==EFI_ACCESS_DENIED) {
#ifdef FABL_TB323FU_DEFER_LOG
        deferred_result=deferred_label(before,deferred_view(&full));
#endif
        trace(not_written ? "BLS_OUT_UNCHANGED" :
              image ? "BLS_OUT_UNEXPECTED" : "BLS_OUT_NULL");
        // EFI_ACCESS_DENIED does not grant a loaded-image handle.
        image=NULL;
    }
    if (!observer_ok) {
        if (rc==EFI_SUCCESS) {rc=EFI_DEVICE_ERROR;trace("FILE_OBSERVER");}
        goto done;
    }
    if (rc!=EFI_SUCCESS) goto done;
    trace("FILE_CHILD");
    if (!image) {rc=EFI_PROTOCOL_ERROR;goto done;}
    if (!io->Media || io->Media->MediaId!=id || !io->Media->MediaPresent ||
        GetProtocol(disk,&gEfiSimpleFileSystemProtocolGuid)!=fs) {
        rc=EFI_MEDIA_CHANGED;
        goto done;
    }
    const EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    rc=EFI_COMPROMISED_DATA;
    if (!li || li->ParentHandle!=gImageHandle || li->SystemTable!=gST ||
        li->DeviceHandle!=disk || li->ImageCodeType!=EfiLoaderCode ||
        li->LoadOptions || li->LoadOptionsSize || !li->FilePath ||
        CompareMem(li->FilePath,node.Data,4) ||
        CompareMem(li->FilePath,node.Data,node.Len) ||
        CompareMem((const UINT8 *)li->FilePath+node.Len,gUefiEndNode,4)) goto done;
    trace("FILE_CONTENTS");
    if (!loaded_kernel_matches(li,bytes)) goto done;
    *out=image;
    image=NULL;
    rc=EFI_SUCCESS;
done:
    if (image) gBS->UnloadImage(image);
    BufferFree(&node);
    BufferFree(&full);
    return rc;
}
