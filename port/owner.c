/* QEMU only. No session protocol, pre-captured mode, slot argument or filename. */
#include "efi/android_efi.h"
#include "state_bindings.h"
#include "reset.h"

static UINT8 scenario, reads, clears, strokes;
static EFI_EVENT event;
static volatile UINTN *pending;
static UINTN polls;
static EFI_STATUS EFIAPI reason(Reason *r, UINT32 *out, CHAR16 *s, UINT32 *n) {
    if (++reads!=1 || !out || s || n || scenario==3) return EFI_DEVICE_ERROR;
    *out=scenario==1?2:scenario==2?0x53:0;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI clear(Reason *r) { clears++; return EFI_ACCESS_DENIED; }
static EFI_STATUS EFIAPI pop(EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *self,EFI_KEY_DATA *out) {
    strokes++;
    if (scenario!=4 && scenario!=24) return EFI_NOT_READY;
    out->Key.ScanCode=SCAN_DOWN;
    return EFI_SUCCESS;
}
static VOID EFIAPI peek(EFI_EVENT e,VOID *ctx) {
    polls++;
    if (scenario==26) *pending=1;
    if ((scenario==4 || scenario==24) && !strokes) gBS->SignalEvent(e);
}

// Only the lab owner sets up these fields. The driver is not started.
// Actual driver event and keystroke routines run in the separate CPU replay.
static EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *input_fixture(EFI_HANDLE disk,EFI_HANDLE *driver) {
    OABL_BUFFER src={0};
    BOOLEAN direct=scenario==23 || scenario==24;
    if (read_file(disk,"\\input.efi",0xd000,&src)) return NULL;
    EFI_STATUS rc=gBS->LoadImage(FALSE,gImageHandle,NULL,src.Data,src.Len,driver);
    BufferFree(&src);
    if (rc || !*driver) return NULL;
    EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(*driver,&gEfiLoadedImageProtocolGuid);
    if (!li || !li->ImageBase || li->ImageSize!=(direct?0xa000:0xd000)) return NULL;
    UINT8 *base=li->ImageBase;
    EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *keys=(VOID *)(base+(direct?0x8140:0xb1b0));
    if (!direct) {
        pending=(volatile UINTN *)(base+0xb210);
        if (scenario==20) *pending=1;
        if (scenario==21) base[0xb170]=0;
    }
    keys->WaitForKeyEx=event;
    if (scenario==25) keys->ReadKeyStrokeEx=pop;
    return keys;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    UefiInit(image,st);
    trace("BEGIN");
#ifdef FOREIGN_OWNER
    if (st->Hdr.Revision==0) return EFI_UNSUPPORTED;
#endif
    EFI_LOADED_IMAGE_PROTOCOL *owner=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    OABL_BUFFER test={0};
    if (!owner || read_file(owner->DeviceHandle,"\\case",1,&test)!=EFI_SUCCESS || test.Len!=1)
        return EFI_ABORTED;
    scenario=test.Data[0];
    BufferFree(&test);
    Reason reset={scenario==6?0x10001:0x10002,reason,clear};
    EFI_HANDLE rh=NULL, second=NULL, keys=NULL;
    if (scenario!=5 && gBS->InstallProtocolInterface(&rh,&reason_guid,EFI_NATIVE_INTERFACE,&reset)) return EFI_ABORTED;
    if (scenario==7 && gBS->InstallProtocolInterface(&second,&reason_guid,EFI_NATIVE_INTERFACE,&reset)) return EFI_ABORTED;
    EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL other={.ReadKeyStrokeEx=pop};
    EFI_HANDLE driver=NULL;
    if (gBS->CreateEvent(EVT_NOTIFY_WAIT,TPL_NOTIFY,peek,NULL,&event)) return EFI_ABORTED;
    other.WaitForKeyEx=event;
    EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL *input=scenario==22?&other:input_fixture(owner->DeviceHandle,&driver);
    if (!input) { trace("FIXTURE_ERROR");return EFI_ABORTED; }
    if (scenario!=8 && gBS->InstallProtocolInterface(&keys,&gEfiSimpleTextInputExProtocolGuid,EFI_NATIVE_INTERFACE,input))
        return EFI_ABORTED;
    EFI_HANDLE original=st->ConsoleInHandle;
    st->ConsoleInHandle=keys;
    EFI_HANDLE src=metadata_volume(test_map.efisp,NULL);
    EFI_BLOCK_IO_PROTOCOL *io=GetProtocol(src,&gEfiBlockIoProtocolGuid);
    EFI_PHYSICAL_ADDRESS buf=0;
    const UINTN n=3*1024*1024;
    if (!io || gBS->AllocatePages(AllocateAnyPages,EfiLoaderData,n/4096,&buf) ||
        io->ReadBlocks(io,io->Media->MediaId,0,n,(VOID *)(UINTN)buf)) return EFI_ABORTED;
    if (scenario==18 || scenario==19) {
        OABL_BUFFER prior={0};
        if (read_file(owner->DeviceHandle,"\\original",n,&prior)!=EFI_SUCCESS || prior.Len!=n)
            return EFI_ABORTED;
        CopyMem((VOID *)(UINTN)buf,prior.Data,n);
        BufferFree(&prior);
    }
    EFI_HANDLE child=NULL;
    EFI_DEVICE_PATH_PROTOCOL *path=scenario==10?GetProtocol(src,&gEfiDevicePathProtocolGuid):NULL;
    if (gBS->LoadImage(FALSE,image,path,(VOID *)(UINTN)buf,n,&child) || !child) return EFI_LOAD_ERROR;
    EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(child,&gEfiLoadedImageProtocolGuid);
    if (!li || li->ParentHandle!=image || (scenario!=10 && (li->DeviceHandle || li->FilePath))) return EFI_ABORTED;
    if (scenario==11) { li->LoadOptions=&scenario;li->LoadOptionsSize=1; }
    if (scenario==12) li->ParentHandle=child;
    if (scenario==13) li->ImageSize--;
    trace(path?"HAS_PATH":"BUFFER_3M");
    EFI_STATUS rc=gBS->StartImage(child,NULL,NULL);
    if (gBS->FreePages(buf,n/4096) || strokes || clears || reads>1 ||
        st->ConsoleInHandle!=keys || GetProtocol(image,&gEfiLoadedImageProtocolGuid)!=owner) return EFI_ABORTED;
    trace(rc==EFI_SUCCESS?"RETURN_OK":rc==EFI_UNSUPPORTED?"RETURN_DECLINED":"RETURN_ERROR");
    trace(reads?"ONE_PEEK":"NO_PEEK");
    if (scenario==4 || scenario==24) {
        EFI_KEY_DATA key={0};
        if (pop(input,&key)!=EFI_SUCCESS || key.Key.ScanCode!=SCAN_DOWN) return EFI_ABORTED;
        trace("KEY_RETAINED");
    }
    if (scenario==20 || scenario==26) {
        trace(pending && *pending==1 ? "QUEUE_RETAINED" : "QUEUE_CHANGED");
        if (polls!=(scenario==20?0:1)) trace("UNEXPECTED_POLL");
    }
    st->ConsoleInHandle=original;
    if ((keys && gBS->UninstallProtocolInterface(keys,&gEfiSimpleTextInputExProtocolGuid,input)) ||
        (driver && gBS->UnloadImage(driver)) ||
        gBS->CloseEvent(event) || (rh && gBS->UninstallProtocolInterface(rh,&reason_guid,&reset)) ||
        (second && gBS->UninstallProtocolInterface(second,&reason_guid,&reset))) return EFI_ABORTED;
    trace("STOCK");
    trace("END");
    return EFI_SUCCESS;
}
