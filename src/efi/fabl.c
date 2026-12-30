#include "firmware.h"
#include "bindings.h"

static enum Destination menu(void) {
    if (!gST->ConIn || !gST->ConOut) return ANDROID;
    gST->ConOut->OutputString(gST->ConOut,
        L"\r\nFreedom    [1] Android    [2] Freedom Linux\r\n");
    EFI_EVENT events[2]={gST->ConIn->WaitForKey,NULL};
    if (gBS->CreateEvent(EVT_TIMER,0,NULL,NULL,&events[1])!=EFI_SUCCESS) return ANDROID;
    enum Destination selected=ANDROID;
    UINTN which;
    if (gBS->SetTimer(events[1],TimerRelative,150000000)==EFI_SUCCESS) {
        while (gBS->WaitForEvent(2,events,&which)==EFI_SUCCESS && which==0) {
            EFI_INPUT_KEY key;
            if (gST->ConIn->ReadKeyStroke(gST->ConIn,&key)!=EFI_SUCCESS) break;
            if (key.UnicodeChar=='2') { selected=LINUX; break; }
            if (key.UnicodeChar=='1' || key.ScanCode==SCAN_ESC) break;
        }
    }
    gBS->CloseEvent(events[1]);
    return selected;
}

static BOOLEAN read_preference(EFI_HANDLE disk, UINT8 *preference) {
    OABL_BUFFER data={0};
    EFI_STATUS rc=read_file(disk,"\\EFI\\Freedom\\settings.bin",16,&data);
    if (rc==EFI_NOT_FOUND) {
        *preference=MENU;
        return TRUE;
    }
    BOOLEAN valid=rc==EFI_SUCCESS && data.Len==16 && !CompareMem(data.Data,"FABLSET1",8) &&
                  data.Data[8]<=MENU && !data.Data[9] && !data.Data[10] && !data.Data[11] &&
                  ReadLe32(data.Data+12)==CalculateCrc32(data.Data,12);
    if (valid) *preference=data.Data[8];
    BufferFree(&data);
    return valid;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image,EFI_SYSTEM_TABLE *st) {
    UefiInit(image,st);
    trace("FABL");
    EFI_LOADED_IMAGE_PROTOCOL *self=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    if (!self || !self->DeviceHandle || self->DeviceHandle!=volume(&fabl_part) ||
        !on_provisioned_disk(self->DeviceHandle,&anchor_part) ||
        !self->LoadOptions || self->LoadOptionsSize!=sizeof(Handoff))
        return EFI_ACCESS_DENIED;
    Handoff args;
    CopyMem(&args,self->LoadOptions,sizeof args);
    if (args.request.stock!=STOCK_NORMAL || args.request.board_matches!=1) {
        trace("STOCK_PRIORITY");
        return EFI_SUCCESS;
    }
    UINT8 preference;
    if (!read_preference(self->DeviceHandle,&preference) || args.request.settings_valid!=1) {
        trace("INVALID_SETTINGS");
        return EFI_SUCCESS;
    }
    if (args.request.selected==3) args.request.selected=preference;
    enum Destination choice=decide(&args.request);
    if (choice==MENU) choice=menu();
    if (choice==ANDROID) {
        trace("ANDROID_CHOICE");
        return EFI_SUCCESS;
    }
    return probe_linux(&args);
}
