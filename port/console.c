#include "console.h"

// TB323FU 2.0.11.043. RVAs belong to the driver that publishes the console
// interface. The hashed ranges include the read and event handlers, excluding
// PE fixups. This is a layout check, not a substitute for firmware trust.
typedef struct {
    UINT32 image_bytes, interface_rva, reset_rva, read_rva, text_end;
    UINT8 text_digest[32];
} InputLayout;

static const InputLayout splitter = {
    0xd000, 0xb1b0, 0x1588, 0x1644, 0x7000,
    {0x77,0x1d,0x5c,0x0e,0x4b,0x75,0x8d,0x6e,0xa2,0xb4,0xdf,0x8a,0x11,0xf2,0x66,0xca,
     0x4f,0xf2,0x96,0x04,0xff,0xc6,0x6d,0x8c,0xaf,0xb2,0x15,0x3a,0x20,0x78,0x0f,0x72}
};
static const InputLayout buttons = {
    0xa000, 0x8140, 0x1614, 0x162c, 0x3500,
    {0x44,0xc9,0x63,0xe3,0x39,0x48,0x67,0x0b,0x64,0xf9,0x6a,0xed,0x41,0xe0,0x87,0x7f,
     0xed,0x50,0x4f,0x7b,0x82,0x26,0xaa,0xbe,0x53,0x8d,0x7b,0x88,0xe4,0x75,0x70,0x12}
};

static BOOLEAN match_input(const EFI_LOADED_IMAGE_PROTOCOL *driver,
                           const EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *input,
                           const InputLayout *layout) {
    UINTN base=(UINTN)driver->ImageBase;
    if (!base || driver->ImageCodeType!=EfiBootServicesCode ||
        driver->ImageSize!=layout->image_bytes || base>MAX_UINTN-layout->image_bytes ||
        (UINTN)input!=base+layout->interface_rva ||
        (UINTN)input->Reset!=base+layout->reset_rva ||
        (UINTN)input->ReadKeyStrokeEx!=base+layout->read_rva) return FALSE;
    UINT8 hash[32];
    Sha256((const UINT8 *)(base+0x1100),layout->text_end-0x1100,hash);
    return !CompareMem(hash,layout->text_digest,sizeof hash);
}

BOOLEAN tb323fu_input_idle(EFI_SYSTEM_TABLE *st) {
    if (!st || !st->ConsoleInHandle || !gBS->CheckEvent) return FALSE;
    EFI_HANDLE console=st->ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *input=GetProtocol(console,&gEfiSimpleTextInputExProtocolGuid);
    if (!input || !input->WaitForKeyEx) return FALSE;
    EFI_EVENT event=input->WaitForKeyEx;
    EFI_HANDLE *images=NULL;
    UINTN count=LocateHandles(&gEfiLoadedImageProtocolGuid,&images);
    if (!images) return FALSE;
    UINTN matches=0;
    const volatile UINTN *queued=NULL;
    for (UINTN i=0;i<count;i++) {
        EFI_LOADED_IMAGE_PROTOCOL *driver=GetProtocol(images[i],&gEfiLoadedImageProtocolGuid);
        if (!driver || driver->SystemTable!=st) continue;
        if (match_input(driver,input,&splitter)) {
            const UINT8 *context=(const UINT8 *)driver->ImageBase+0xb170;
            if (ReadLe32(context)!=0x70536954U) continue;
            // ConSplitterDxe+0x5294 drains this queue before polling the
            // devices. Its wait callback at +0x3728 only polls the devices.
            queued=(const volatile UINTN *)(context+160);
            matches++;
        } else if (match_input(driver,input,&buttons)) {
            matches++;
        }
    }
    if (gBS->FreePool(images) || matches!=1 || (queued && *queued)) return FALSE;
    if (gBS->CheckEvent(event)!=EFI_NOT_READY) return FALSE;
    // The wait notification may have dispatched another input callback.
    return st->ConsoleInHandle==console &&
           GetProtocol(console,&gEfiSimpleTextInputExProtocolGuid)==input &&
           input->WaitForKeyEx==event && (!queued || !*queued);
}
