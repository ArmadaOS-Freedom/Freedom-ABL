// SPDX-License-Identifier: GPL-3.0-only
// Included only in the native transfer build, after the disk and platform checks.
#pragma once

#if defined(__aarch64__) && !defined(CHECK_TRANSFER)
static BOOLEAN boot_el_supported(void) {
    UINT64 el;
    __asm__ volatile("mrs %0, CurrentEL":"=r"(el));
    return el==4 || el==8;
}
static VOID *boot_pointer(UINT64 address) {return (VOID *)(UINTN)address;}
extern _Noreturn void fabl_enter_linux(UINT64,UINT64,UINT64,UINT64,UINT64);
#elif defined(CHECK_TRANSFER) && defined(__x86_64__) && !defined(_WIN32)
extern BOOLEAN boot_el_supported(void);
extern VOID *boot_pointer(UINT64);
extern void fabl_enter_linux(UINT64,UINT64,UINT64,UINT64,UINT64);
#else
#error Invalid native transfer target
#endif

static BOOLEAN matches_source(const FileRef *file,const VOID *data) {
    UINT8 digest[32];
    Sha256(data,file->bytes,digest);
    return !CompareMem(file->sha256,digest,sizeof digest);
}

// Re-acquire the very same addresses with distinct code and data types.
// Do not change page attributes or try another address on refusal.
static EFI_STATUS boot_pages(DiskHold *hold,const char **stage) {
    UINT64 image=(native_image_bytes+65535)&~65535ULL;
    UINT64 data=(((UINT64)file_ramdisk.bytes+65535)&~65535ULL)+256*1024;
    UINT64 base=hold->area[0].start;
    UINT64 rd=hold->count==1?base+image:hold->area[1].start;
    const DiskArea area[2]={{base,image},{rd,data}};
    *stage="ARM64_BOOT_PAGES";
    if (!base || (base&0x1fffff) || !rd || (rd&65535) ||
        (hold->count==1 ? hold->area[0].bytes!=image+data :
         hold->count!=2 || hold->area[0].bytes!=image || hold->area[1].bytes!=data) ||
        image<file_kernel.bytes || (base<rd+data && rd<base+image) ||
        base+image>1ULL<<32 || rd+data>1ULL<<32) return EFI_COMPROMISED_DATA;
    if (!release_pages(hold)) {
        arm64_pages='F';
        *stage="ARM64_RELEASE";
        return EFI_DEVICE_ERROR;
    }
    for (UINTN i=0;i<2;i++) {
        EFI_PHYSICAL_ADDRESS actual=area[i].start;
        EFI_STATUS rc=gBS->AllocatePages(AllocateAddress,i?EfiLoaderData:EfiLoaderCode,
                                       area[i].bytes>>12,&actual);
        if (rc!=EFI_SUCCESS) return rc;
        hold->area[hold->count++]=(DiskArea){actual,area[i].bytes};
        if (actual!=area[i].start) return EFI_DEVICE_ERROR;
    }
    hold->kernel_code=TRUE;
    return EFI_SUCCESS;
}

static EFI_STATUS boot_authenticated(const DiskBuffers *buf,const OABL_BUFFER *dt,
                                     DiskHold *hold,const char **stage) {
    *stage="ARM64_BOOT_SERVICES";
    if (!gImageHandle || !gBS->ExitBootServices || !gRT || !gRT->ResetSystem ||
        !boot_el_supported()) return EFI_UNSUPPORTED;
    *stage="ARM64_BOOT_SOURCE";
    if (!matches_source(&file_board,dt->Data) || !matches_source(&file_ramdisk,buf->initrd))
        return EFI_SECURITY_VIOLATION;
    EFI_STATUS rc=boot_pages(hold,stage);
    if (rc!=EFI_SUCCESS) return rc;
    *stage="ARM64_BOOT_MEMORY";
    UINTN n=read_map(buf->scratch);
    if (!n) {
        *stage="ARM64_BOOT_MEMORY_MAP";
        return EFI_DEVICE_ERROR;
    }
    RamReg ram={0};
    if (!final_projection(buf->scratch,n,hold,&ram,stage)) return EFI_DEVICE_ERROR;

    const DiskArea kernel=hold->area[0],tail=hold->area[1];
    const UINT64 dt_addr=tail.start+tail.bytes-256*1024;
    VOID *image=boot_pointer(kernel.start),*rd=boot_pointer(tail.start);
    VOID *tree=boot_pointer(dt_addr);
    *stage="ARM64_BOOT_IMAGE";
    ZeroMem(image,kernel.bytes);
    CopyMem(image,buf->kernel,file_kernel.bytes);
    ZeroMem(rd,tail.bytes);
    CopyMem(rd,buf->initrd,file_ramdisk.bytes);
    if (!fabl_prepare_image(image,file_kernel.bytes,kernel.bytes,native_image_bytes) ||
        !matches_source(&file_kernel,image) || !matches_source(&file_ramdisk,rd))
        return EFI_SECURITY_VIOLATION;

    // After the first exit attempt, only GetMemoryMap and ExitBootServices
    // remain usable. A partial shutdown cannot return to the menu.
    *stage="ARM64_BOOT_TREE";
    DiskHold final=*hold;
    for (UINTN attempt=0;attempt<2;attempt++) {
        UINTN key=0;
        if (!project_tree(dt,buf->scratch,&final,tree,&key) ||
            !fabl_check_handoff_tree(tree,256*1024,tail.start,file_ramdisk.bytes)) {
            if (!attempt) return EFI_COMPROMISED_DATA;
            break;
        }
        rc=gBS->ExitBootServices(gImageHandle,key);
        if (rc==EFI_SUCCESS) {
            fabl_enter_linux(kernel.start,dt_addr,kernel.bytes,tail.start,tail.bytes);
#ifdef CHECK_TRANSFER
            return EFI_ABORTED; // host observer, never linked into the menu
#endif
        }
        if (rc!=EFI_INVALID_PARAMETER) break;
    }
    gRT->ResetSystem(EfiResetCold,EFI_SUCCESS,0,NULL);
#ifdef CHECK_TRANSFER
    return EFI_DEVICE_ERROR;
#else
    for (;;) __asm__ volatile("wfe");
#endif
}
