/* ARM64 EFI test application. Check the child's view of all three interfaces. */
#include "efi/firmware.h"
#include "expected.h"

extern EFI_GUID gFdtTableGuid;

static BOOLEAN matches(VOID *ptr, UINTN len, const UINT8 expected[32]) {
    UINT8 got[32];
    if (!ptr || !len) return FALSE;
    Sha256(ptr,len,got);
    return !CompareMem(got,expected,32);
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image,EFI_SYSTEM_TABLE *st) {
    UefiInit(image,st);
    EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    if (!li || li->LoadOptionsSize!=expected_options_size ||
        !matches(li->LoadOptions,li->LoadOptionsSize,expected_options)) return EFI_INVALID_PARAMETER;
    trace("CHILD_PARAMS");
    UINT8 *dtb=NULL;
    for (UINTN i=0;i<st->NumberOfTableEntries;i++) {
        EFI_CONFIGURATION_TABLE *table=&st->ConfigurationTable[i];
        if (CompareGuid(&table->VendorGuid,&gFdtTableGuid)) dtb=table->VendorTable;
    }
    if (!dtb || ReadBe32(dtb)!=0xd00dfeed || ReadBe32(dtb+4)!=expected_fdt_size ||
        !matches(dtb,expected_fdt_size,expected_fdt)) return EFI_COMPROMISED_DATA;
    trace("CHILD_DTB");
    // Construct the well-known initrd device path independently of its publisher.
    static UINT8 path[]={4,3,20,0,0x27,0xe4,0x68,0x55,0xfc,0x68,0x3d,0x4f,
                         0xac,0x74,0xca,0x55,0x52,0x31,0xcc,0x68,0x7f,0xff,4,0};
    EFI_DEVICE_PATH_PROTOCOL *left=(VOID *)path;
    EFI_HANDLE handle=NULL;
    if (gBS->LocateDevicePath(&gEfiLoadFile2ProtocolGuid,&left,&handle)!=EFI_SUCCESS ||
        (UINT8 *)left!=path+20) return EFI_NOT_FOUND;
    EFI_LOAD_FILE2_PROTOCOL *load=GetProtocol(handle,&gEfiLoadFile2ProtocolGuid);
    UINTN count=0;
    if (!load || load->LoadFile(load,left,TRUE,&count,NULL)!=EFI_UNSUPPORTED ||
        load->LoadFile(load,left,FALSE,&count,NULL)!=EFI_BUFFER_TOO_SMALL ||
        count!=expected_initrd_size) return EFI_PROTOCOL_ERROR;
    VOID *buf=AllocatePool(count);
    if (!buf) return EFI_OUT_OF_RESOURCES;
    EFI_STATUS status=load->LoadFile(load,left,FALSE,&count,buf);
    BOOLEAN ok=status==EFI_SUCCESS && count==expected_initrd_size && matches(buf,count,expected_initrd);
    FreePool(buf);
    if (!ok) return EFI_CRC_ERROR;
    trace("CHILD_INITRD");
    return EFI_SUCCESS;
}
