// SPDX-License-Identifier: GPL-3.0-or-later
// Temporary transport on the existing 3 MiB partition. No Linux ESP yet.
#include "efi/firmware.h"
#include "trial_payload.h"
#include "touch_payload.h"
#include "efi/android_efi.h"
#include "bindings.h"

static void arm_android_touch(void) {
    EFI_HANDLE src=metadata_volume(&part_efisp,NULL),driver=NULL;
    if (!src || crypto_ed25519_check(touch_sig,touch_key,touch_pe,sizeof touch_pe)) {
        trace("TOUCH_SOURCE");return;
    }
    EFI_STATUS rc=gBS->LoadImage(FALSE,gImageHandle,NULL,(VOID *)touch_pe,sizeof touch_pe,&driver);
    if (rc!=EFI_SUCCESS || !driver) {
        if (driver) gBS->UnloadImage(driver);
        trace("TOUCH_LOAD");return;
    }
    EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(driver,&gEfiLoadedImageProtocolGuid);
    if (!li || li->ParentHandle!=gImageHandle || li->SystemTable!=gST ||
        li->ImageCodeType!=EfiBootServicesCode || li->LoadOptions || li->LoadOptionsSize) {
        gBS->UnloadImage(driver);
        trace("TOUCH_TYPE");return;
    }
    li->LoadOptions=&src;
    li->LoadOptionsSize=sizeof src;
    rc=StartImageFreeExitData(driver);
    if (rc==EFI_SUCCESS) {
        trace("TOUCH_REGISTERED");
        return; // Resident only through the OS handoff.
    }
    if (rc==EFI_NOT_FOUND) trace("TOUCH_REGION");
    else if (rc==EFI_BAD_BUFFER_SIZE) trace("TOUCH_HEADERS");
    else if (rc==EFI_ACCESS_DENIED) trace("TOUCH_MAPPING");
    else if (rc==EFI_NO_MEDIA) trace("TOUCH_SLOT");
    else trace("TOUCH_EVENT");
}

static EFI_STATUS run_menu(const Handoff *args) {
    if (crypto_ed25519_check(menu_sig,menu_key,menu_pe,sizeof menu_pe))
        return EFI_SECURITY_VIOLATION;

    EFI_HANDLE child=NULL;
    EFI_STATUS rc=gBS->LoadImage(FALSE,gImageHandle,NULL,(VOID *)menu_pe,
                                 sizeof menu_pe,&child);
    if (rc!=EFI_SUCCESS || !child) {
        trace(rc==EFI_SECURITY_VIOLATION?"MENU_POLICY_DENIED":"MENU_LOAD_ERROR");
        if (child) gBS->UnloadImage(child);
        return rc==EFI_SUCCESS?EFI_LOAD_ERROR:rc;
    }
    EFI_LOADED_IMAGE_PROTOCOL *loaded=GetProtocol(child,&gEfiLoadedImageProtocolGuid);
    if (!loaded || loaded->SystemTable!=gST || loaded->ParentHandle!=gImageHandle ||
        loaded->ImageCodeType!=EfiLoaderCode || loaded->LoadOptions || loaded->LoadOptionsSize) {
        gBS->UnloadImage(child);
        return EFI_PROTOCOL_ERROR;
    }
    Handoff handoff=*args;
    loaded->LoadOptions=&handoff;
    loaded->LoadOptionsSize=sizeof handoff;
    trace("MENU_START");
    // An EFI application is unloaded on exit. Its success only means return.
    return StartImageFreeExitData(child);
}

EFI_STATUS dispatch(const Handoff *args,EFI_STATUS (*stock)(void)) {
    if (!stock) return EFI_INVALID_PARAMETER;
    if (args && args->request.board_matches==1 && args->request.stock==STOCK_NORMAL) {
        EFI_STATUS rc=run_menu(args);
        if (rc==EFI_SUCCESS || rc==EFI_TIMEOUT || rc==EFI_ABORTED) arm_android_touch();
        trace(rc==EFI_SUCCESS?"MENU_RETURNED":(rc==EFI_TIMEOUT?"MENU_IDLE":"MENU_ERROR"));
    }
    return stock();
}
