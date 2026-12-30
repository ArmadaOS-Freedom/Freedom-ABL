#include "firmware.h"
#include "bindings.h"

#define APP_PATH "\\EFI\\Freedom\\FABL.EFI"
#define SIG_PATH "\\EFI\\Freedom\\FABL.SIG"

static void launch(const Handoff *args) {
    EFI_HANDLE part=volume(&fabl_part), child=NULL;
    OABL_BUFFER app={0},sig={0};
    if (!part) {
        trace("NO_FABL");
        return;
    }
    if (!on_provisioned_disk(part,&anchor_part)) {
        trace("WRONG_DISK");
        return;
    }
    if (read_file(part,APP_PATH,8*1024*1024,&app)!=EFI_SUCCESS) {
        trace("NO_PAYLOAD");
        return;
    }
    if (read_file(part,SIG_PATH,64,&sig)!=EFI_SUCCESS || sig.Len!=64 ||
        crypto_ed25519_check(sig.Data,fabl_key,app.Data,app.Len)!=0) {
        trace("AUTH_FAIL");
        goto done;
    }
    trace("AUTH_OK");
    if (load_verified(part,APP_PATH,&app,&child)!=EFI_SUCCESS) {
        trace("FIRMWARE_DENIED");
        goto done;
    }
    EFI_LOADED_IMAGE_PROTOCOL *loaded=GetProtocol(child,&gEfiLoadedImageProtocolGuid);
    if (!loaded || loaded->DeviceHandle!=part || loaded->ImageCodeType!=EfiLoaderCode) {
        trace("WRONG_ORIGIN");
        gBS->UnloadImage(child);
        goto done;
    }
    Handoff copy=*args;
    loaded->LoadOptions=&copy;
    loaded->LoadOptionsSize=sizeof copy;
    // A returning EFI application has relinquished control. No second launch.
    EFI_STATUS result=gBS->StartImage(child,NULL,NULL);
    if (result!=EFI_SUCCESS) trace("FABL_RETURNED_ERROR");
done:
    BufferFree(&app);
    BufferFree(&sig);
}

// The caller owns Android's original continuation, retry count and slot state.
EFI_STATUS dispatch(const Handoff *args, EFI_STATUS (*stock)(void)) {
    static BOOLEAN entered=FALSE;
    if (!stock || entered) return EFI_ABORTED;
    entered=TRUE;
    trace("BRIDGE");
    // Pending OTA, snapshot merge, recovery and unknown states must reach
    // the original caller even if both added volumes are completely unusable.
    if (!args || args->request.board_matches!=1 || args->request.stock!=STOCK_NORMAL) {
        trace("STOCK_PRIORITY");
    } else {
        launch(args);
    }
    return stock();
}
