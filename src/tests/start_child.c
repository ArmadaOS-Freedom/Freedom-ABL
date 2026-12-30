/* This test adapter cannot execute a real kernel. */
#include "efi/firmware.h"
#include "canary.h"

EFI_STATUS lab_child(EFI_HANDLE *image,const OABL_BUFFER *kernel) {
    UINT8 hash[32];
    Sha256(kernel->Data,kernel->Len,hash);
    if (CompareMem(hash,child_digest,32)) {
        trace("PROBE_ONLY");
        return EFI_SUCCESS;
    }
    trace("START_CHILD");
    EFI_STATUS rc=gBS->StartImage(*image,NULL,NULL);
    // The firmware unloads a returning EFI application.
    *image=NULL;
    if (rc==EFI_SUCCESS) trace("CHILD_RETURN");
    else trace("CHILD_ERROR");
    return rc;
}
