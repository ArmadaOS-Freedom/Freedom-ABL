/* Built only for an ephemeral QEMU virt test. Pin all four inputs to the VM. */
#include "efi/firmware.h"
#include "Base/Print.h"

typedef struct {
    UINT8 kernel[32],initrd[32],dtb[32],command[32];
} VmAssets;

#include "vm_assets.h"

#ifdef FABL_LAB_BLI
static EFI_GUID bli_vendor={0x4a67b082,0x0a4c,0x41cf,
    {0xb6,0xc7,0x44,0x0b,0x29,0xbb,0x8c,0x4f}};
static EFI_GUID lab_vendor={0x8b25343f,0xe508,0x4a05,
    {0x88,0x87,0xfb,0x34,0xfd,0xa3,0x2f,0x3c}};
static CHAR16 esp_var[]=L"LoaderDevicePartUUID";
static CHAR16 entry_var[]=L"LoaderEntrySelected";
static CHAR16 catalog_var[]=L"FablLabCatalogSha256";

static EFI_STATUS write_bli(CHAR16 *name,const CHAR8 *value) {
    UINTN units=0;
    CHAR16 *wide=Utf16FromText(TextOf(value),&units);
    if (!wide) return EFI_OUT_OF_RESOURCES;
    EFI_STATUS rc=gRT->SetVariable(name,&bli_vendor,
        EFI_VARIABLE_BOOTSERVICE_ACCESS|EFI_VARIABLE_RUNTIME_ACCESS,
        (units+1)*sizeof(*wide),wide);
    FreePool(wide);
    return rc;
}

static EFI_STATUS report_selection(const LinuxSelection *selection) {
    UINTN size=0;
    if (gRT->GetVariable(esp_var,&bli_vendor,NULL,&size,NULL)!=EFI_NOT_FOUND) return EFI_ALREADY_STARTED;
    size=0;
    if (gRT->GetVariable(entry_var,&bli_vendor,NULL,&size,NULL)!=EFI_NOT_FOUND) return EFI_ALREADY_STARTED;
    size=0;
    if (gRT->GetVariable(catalog_var,&lab_vendor,NULL,&size,NULL)!=EFI_NOT_FOUND) return EFI_ALREADY_STARTED;
    CONST UINT8 *guid=selection->esp->id;
    CHAR8 *part_uuid=SPrintAlloc("%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
        (UINT32)ReadLe32(guid),(UINT32)ReadLe16(guid+4),(UINT32)ReadLe16(guid+6),
        (UINT32)guid[8],(UINT32)guid[9],(UINT32)guid[10],(UINT32)guid[11],(UINT32)guid[12],
        (UINT32)guid[13],(UINT32)guid[14],(UINT32)guid[15]);
    if (!part_uuid) return EFI_OUT_OF_RESOURCES;
    EFI_STATUS rc=write_bli(esp_var,part_uuid);
    FreePool(part_uuid);
    if (rc!=EFI_SUCCESS) return rc;
    rc=write_bli(entry_var,selection->entry_id);
    if (rc==EFI_SUCCESS) {
        rc=gRT->SetVariable(catalog_var,&lab_vendor,
            EFI_VARIABLE_BOOTSERVICE_ACCESS|EFI_VARIABLE_RUNTIME_ACCESS,
            sizeof(selection->catalog_digest),(VOID *)selection->catalog_digest);
        if (rc==EFI_SUCCESS) return rc;
        if (gRT->SetVariable(entry_var,&bli_vendor,0,0,NULL)!=EFI_SUCCESS) rc=EFI_DEVICE_ERROR;
    }
    if (gRT->SetVariable(esp_var,&bli_vendor,0,0,NULL)!=EFI_SUCCESS) rc=EFI_DEVICE_ERROR;
    return rc;
}
#endif

EFI_STATUS lab_guest(EFI_HANDLE *image,const OABL_BUFFER *kernel,const OABL_BUFFER *initrd,
                     const OABL_BUFFER *dtb,const char *cmd,const LinuxSelection *selection) {
    VmAssets actual;
    Sha256(kernel->Data,kernel->Len,actual.kernel);
    Sha256(initrd->Data,initrd->Len,actual.initrd);
    Sha256(dtb->Data,dtb->Len,actual.dtb);
    Sha256(cmd,AsciiStrLen(cmd),actual.command);
    BOOLEAN valid=FALSE;
    for (UINTN i=0;i<sizeof(vm_assets)/sizeof(vm_assets[0]);i++) {
        if (!CompareMem(&actual,&vm_assets[i],sizeof(actual))) valid=TRUE;
    }
    if (!valid) {
        trace("VM_MISMATCH");
        return EFI_SECURITY_VIOLATION;
    }
#ifdef FABL_LAB_BLI
    EFI_STATUS vars=report_selection(selection);
    if (vars!=EFI_SUCCESS) {
        trace("BLI_ERROR");
        return vars;
    }
    trace("BLI_REPORTED");
#endif
    trace("START_VM_KERNEL");
    EFI_STATUS rc=gBS->StartImage(*image,NULL,NULL);
    *image=NULL;
#ifdef FABL_LAB_BLI
    EFI_STATUS clear_catalog=gRT->SetVariable(catalog_var,&lab_vendor,0,0,NULL);
    EFI_STATUS clear_entry=gRT->SetVariable(entry_var,&bli_vendor,0,0,NULL);
    EFI_STATUS clear_esp=gRT->SetVariable(esp_var,&bli_vendor,0,0,NULL);
    if (clear_catalog!=EFI_SUCCESS || clear_entry!=EFI_SUCCESS || clear_esp!=EFI_SUCCESS) {
        trace("BLI_RESTORE_ERROR");
        return EFI_DEVICE_ERROR;
    }
#endif
    trace("VM_RETURNED");
    return rc==EFI_SUCCESS ? EFI_ABORTED : rc;
}
