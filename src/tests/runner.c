/* QEMU-only stand-in for the stock caller. No slot or partition writes. */
#include "efi/firmware.h"

static int fail_stock;
static int returned;
static EFI_STATUS stock(void) {
    if (returned++) {
        trace("RECURSED");
        return EFI_ABORTED;
    }
    trace("STOCK");
    return fail_stock ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    UefiInit(image,st);
    trace("BEGIN");
    EFI_LOADED_IMAGE_PROTOCOL *self=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    OABL_BUFFER data={0};
    if (!self || read_file(self->DeviceHandle,"\\case.bin",sizeof(Handoff)+1,&data)!=EFI_SUCCESS ||
        data.Len!=sizeof(Handoff)+1) {
        trace("BAD_FIXTURE");
        trace("END");
        return EFI_ABORTED;
    }
    Handoff args;
    CopyMem(&args,data.Data,sizeof args);
    fail_stock=data.Data[sizeof args];
    BufferFree(&data);
    EFI_STATUS rc=dispatch(&args,stock);
    if (rc!=EFI_SUCCESS) trace("STOCK_ERROR");
    if (returned!=1) trace("RETURN_COUNT");
    trace("END");
    return rc;
}
