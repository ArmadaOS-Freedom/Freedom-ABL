#include "firmware.h"

// Standard Linux EFI stub initrd interface, kept alive until the child returns.
static EFI_GUID initrd_media={0x5568e427,0x68fc,0x4f3d,
    {0xac,0x74,0xca,0x55,0x52,0x31,0xcc,0x68}};
extern EFI_GUID gFdtTableGuid;
#ifdef FABL_LAB_CHILD
EFI_STATUS lab_child(EFI_HANDLE *image,const OABL_BUFFER *kernel);
#elif defined(FABL_LAB_GUEST)
EFI_STATUS lab_guest(EFI_HANDLE *image,const OABL_BUFFER *kernel,const OABL_BUFFER *initrd,
                     const OABL_BUFFER *dtb,const char *cmd,const LinuxSelection *selection);
#endif

typedef struct {
    EFI_LOAD_FILE2_PROTOCOL proto;
    OABL_BUFFER *data;
    UINT8 path[24];
} Ramdisk;

static EFI_STATUS EFIAPI fetch(EFI_LOAD_FILE2_PROTOCOL *self,EFI_DEVICE_PATH_PROTOCOL *path,
                                BOOLEAN boot_policy,UINTN *n,VOID *dst) {
    if (!self || !n || !path) return EFI_INVALID_PARAMETER;
    if (boot_policy) return EFI_UNSUPPORTED;
    if (CompareMem(path,gUefiEndNode,4)) return EFI_NOT_FOUND;
    OABL_BUFFER *src=((Ramdisk *)self)->data;
    if (!dst || *n<src->Len) {
        *n=src->Len;
        return EFI_BUFFER_TOO_SMALL;
    }
    CopyMem(dst,src->Data,src->Len);
    *n=src->Len;
    return EFI_SUCCESS;
}

static EFI_STATUS readback(Ramdisk *rd,EFI_HANDLE expected) {
    EFI_HANDLE h=NULL;
    EFI_DEVICE_PATH_PROTOCOL *path=(EFI_DEVICE_PATH_PROTOCOL *)rd->path;
    EFI_STATUS rc=gBS->LocateDevicePath(&gEfiLoadFile2ProtocolGuid,&path,&h);
    if (rc!=EFI_SUCCESS || h!=expected) return EFI_NOT_FOUND;
    EFI_LOAD_FILE2_PROTOCOL *p=GetProtocol(h,&gEfiLoadFile2ProtocolGuid);
    UINTN n=0;
    if (!p || p->LoadFile(p,path,FALSE,&n,NULL)!=EFI_BUFFER_TOO_SMALL || n!=rd->data->Len)
        return EFI_PROTOCOL_ERROR;
    VOID *copy=AllocatePool(n);
    if (!copy) return EFI_OUT_OF_RESOURCES;
    rc=p->LoadFile(p,path,FALSE,&n,copy);
    if (rc==EFI_SUCCESS && (n!=rd->data->Len || CompareMem(copy,rd->data->Data,n)))
        rc=EFI_CRC_ERROR;
    FreePool(copy);
    return rc;
}

static VOID *current_fdt(VOID) {
    for (UINTN n=0; n<gST->NumberOfTableEntries; n++) {
        EFI_CONFIGURATION_TABLE *t=&gST->ConfigurationTable[n];
        if (CompareGuid(&t->VendorGuid,&gFdtTableGuid)) return t->VendorTable;
    }
    return NULL;
}

#ifdef FABL_TB323FU_FILE13
EFI_STATUS prepare_loaded_kernel(EFI_HANDLE disk,EFI_HANDLE image,const char *cmdline,
                                 OABL_BUFFER *initrd,OABL_BUFFER *dtb,
                                 const LinuxSelection *selection) {
    EFI_STATUS rc=EFI_SUCCESS;
#else
EFI_STATUS prepare_kernel(EFI_HANDLE disk,const char *path,const char *cmdline,
                          OABL_BUFFER *kernel,OABL_BUFFER *initrd,OABL_BUFFER *dtb,
                          const LinuxSelection *selection) {
    EFI_HANDLE image=NULL;
#endif
    EFI_HANDLE h=NULL,old=NULL;
    UINTN units=0;
    CHAR16 *wide=NULL;
    Ramdisk rd={{fetch},initrd,{MEDIA_DEVICE_PATH,MEDIA_VENDOR_DP,20,0}};
    CopyMem(rd.path+4,&initrd_media,16);
    CopyMem(rd.path+20,gUefiEndNode,4);
    EFI_DEVICE_PATH_PROTOCOL *device_path=(EFI_DEVICE_PATH_PROTOCOL *)rd.path;
    if (gBS->LocateDevicePath(&gEfiLoadFile2ProtocolGuid,&device_path,&old)!=EFI_NOT_FOUND) {
        if (image) gBS->UnloadImage(image);
        trace("INITRD_CONFLICT");
        return EFI_ALREADY_STARTED;
    }
#ifndef FABL_TB323FU_FILE13
#ifdef FABL_TB323FU_OBSERVE_12
    const char *stage=NULL;
    EFI_STATUS rc=load_verified_report(disk,path,kernel,&image,&stage);
#else
    EFI_STATUS rc=load_verified(disk,path,kernel,&image);
#endif
    if (rc!=EFI_SUCCESS) {
#ifdef FABL_TB323FU_OBSERVE_12
        trace(stage);
#elif defined(FABL_TB323FU_GEN12)
        trace("LOAD_IMAGE");
#else
        trace("LOAD_DENIED");
#endif
        return rc;
    }
#endif
    trace("LINUX_LOADED");
    EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    rc=EFI_SECURITY_VIOLATION;
    if (!li || li->DeviceHandle!=disk || li->ImageCodeType!=EfiLoaderCode) {
#ifdef FABL_TB323FU_GEN12
        trace(!li ? "LOAD_PROTOCOL" : li->DeviceHandle!=disk ? "LOAD_DEVICE" : "LOAD_TYPE");
#endif
        goto done;
    }
    wide=Utf16FromText(TextOf(cmdline),&units);
    if (!wide || !units || units>8191) goto done;
    li->LoadOptions=wide;
    li->LoadOptionsSize=(UINT32)((units+1)*2);
    trace("OPTIONS_OK");
    rc=gBS->InstallMultipleProtocolInterfaces(&h,&gEfiDevicePathProtocolGuid,rd.path,
                                              &gEfiLoadFile2ProtocolGuid,&rd.proto,NULL);
    if (rc!=EFI_SUCCESS) goto done;
    rc=readback(&rd,h);
    if (rc!=EFI_SUCCESS) goto uninstall;
    trace("INITRD_OK");
    VOID *prior=current_fdt();
    EFI_PHYSICAL_ADDRESS copy=0;
    UINTN pages=EFI_SIZE_TO_PAGES(dtb->Len);
#ifndef FABL_LAB_CHILD
    pages++;
#endif
    rc=gBS->AllocatePages(AllocateAnyPages,EfiACPIReclaimMemory,pages,&copy);
    if (rc!=EFI_SUCCESS) goto uninstall;
#ifdef FABL_LAB_CHILD
    CopyMem((VOID *)(UINTN)copy,dtb->Data,dtb->Len);
#else
    rc=selection_dtb(dtb,selection,(UINT8 *)(UINTN)copy,EFI_PAGES_TO_SIZE(pages));
    if (rc!=EFI_SUCCESS) {
        trace("BAD_SELECTION_DTB");
        goto free_fdt;
    }
#endif
    rc=gBS->InstallConfigurationTable(&gFdtTableGuid,(VOID *)(UINTN)copy);
    if (rc==EFI_SUCCESS) {
        if (current_fdt()!=(VOID *)(UINTN)copy) {
            rc=EFI_PROTOCOL_ERROR;
        } else {
            trace("DTB_READY");
#ifdef FABL_LAB_CHILD
            rc=lab_child(&image,kernel);
#elif defined(FABL_LAB_GUEST)
            rc=lab_guest(&image,kernel,initrd,dtb,cmdline,selection);
#elif defined(FABL_TB323FU_GEN12)
            trace("LINUX_START");
            rc=StartImageFreeExitData(image);
            // The firmware unloads an application when it exits.
            image=NULL;
            trace("LINUX_RETURN");
#else
            trace("PROBE_ONLY");
#endif
        }
        EFI_STATUS back=gBS->InstallConfigurationTable(&gFdtTableGuid,prior);
        if (back!=EFI_SUCCESS || current_fdt()!=prior) {
            trace("RESTORE_ERROR");
            rc=EFI_DEVICE_ERROR;
            goto uninstall;
        }
        trace("DTB_RESTORED");
    }
#ifndef FABL_LAB_CHILD
free_fdt:
#endif
    gBS->FreePages(copy,pages);
uninstall:
    if (gBS->UninstallMultipleProtocolInterfaces(h,&gEfiLoadFile2ProtocolGuid,&rd.proto,
                            &gEfiDevicePathProtocolGuid,rd.path,NULL)!=EFI_SUCCESS) {
        trace("RESTORE_ERROR");
        rc=EFI_DEVICE_ERROR;
    }
done:
    if (image) {
        if (li) {li->LoadOptions=NULL; li->LoadOptionsSize=0;}
        if (gBS->UnloadImage(image)!=EFI_SUCCESS) rc=EFI_DEVICE_ERROR;
    }
    FreePool(wide);
    if (rc==EFI_SUCCESS) trace("RESOURCES_RELEASED");
    return rc;
}
