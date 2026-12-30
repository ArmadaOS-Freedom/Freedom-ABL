/* SDK tests use the simulated parent handle on a read-only virtual boot LUN. */
#include "efi/android_efi.h"
#include "state_bindings.h"

static unsigned returned;
static EFI_STATUS fallback(void) {
    trace(returned++ ? "RECURSED" : "STOCK");
    return EFI_SUCCESS;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    UefiInit(image,st);
    trace("BEGIN");
    EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    OABL_BUFFER intent={0};
    if (!li || read_file(li->DeviceHandle,"\\intent",4,&intent)!=EFI_SUCCESS || intent.Len!=4) {
        trace("BAD_FIXTURE");
        trace("END");
        return EFI_ABORTED;
    }
    EFI_HANDLE origin=metadata_volume(intent.Data[3] ? test_map.abl[0] : test_map.efisp,NULL);
    BootContext context={origin,intent.Data[0],intent.Data[1],intent.Data[2]};
    BufferFree(&intent);
    EFI_STATUS rc=route_from_efi(&test_map,&context,fallback);
    if (rc!=EFI_SUCCESS || returned!=1) trace("RETURN_COUNT");
    trace("END");
    return rc;
}
