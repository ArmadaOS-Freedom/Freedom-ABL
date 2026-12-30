#include "entry.h"

/* A return from this application is a yield to StartImage's owner. It is
 * never a request to search the disk for ABL, start Android or reset. */
static BOOLEAN entered, yielded;

static EFI_STATUS finish(void) {
    if (yielded) return EFI_ALREADY_STARTED;
    yielded=TRUE;
    trace("YIELD");
    return EFI_SUCCESS;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    if (!st || !image) return EFI_INVALID_PARAMETER;
    if (entered) return EFI_ALREADY_STARTED;
    entered=TRUE;
    UefiInit(image,st);
    const EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    if (!li || !li->ParentHandle || li->ParentHandle==image || !li->DeviceHandle ||
        li->ImageCodeType!=EfiLoaderCode || li->SystemTable!=st ||
        li->LoadOptionsSize!=0 || li->LoadOptions!=NULL) {
        trace("ENTRY_UNBOUND");
        return EFI_UNSUPPORTED;
    }
    PlatformSession s={0};
    if (platform_session(image,li,&s)!=EFI_SUCCESS || !s.map || !s.map->efisp ||
        s.child!=image || s.parent!=li->ParentHandle || s.source!=li->DeviceHandle) {
        trace("NO_PLATFORM");
        return EFI_UNSUPPORTED;
    }
    trace("ENTRY_BOUND");
    EFI_STATUS rc=route_from_control(s.map,s.source,s.ordinary,s.board_matches,&s.captured,finish);
    if (rc!=EFI_SUCCESS || !yielded) return EFI_ABORTED;
    return EFI_SUCCESS;
}
