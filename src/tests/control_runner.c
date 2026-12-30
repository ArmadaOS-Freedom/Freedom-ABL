/* The controller and caller in this file are QEMU fixtures. */
#include "efi/gbl_control.h"
#include "state_bindings.h"

static unsigned test, first, current_calls, returned;
static ControlSlot sample[2];
static unsigned mode_reads, initial_reads;
static UINT32 original_mode;
static EFI_STATUS original_status;

static EFI_STATUS EFIAPI count(Control *s, UINT8 *n) {
    *n=test==7 ? 1 : 2;
    return test==8 ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS EFIAPI info(Control *s, UINT8 idx, ControlSlot *value) {
    if (idx>1) return EFI_INVALID_PARAMETER;
    *value=sample[idx];
    return test==9 && idx==1 ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS EFIAPI active(Control *s, ControlSlot *value) {
    *value=sample[first];
    current_calls++;
    if (test==15 && current_calls>1) *value=sample[first^1];
    if (test==16 && current_calls>1) value->tries++;
    return test==10 ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS EFIAPI mode(Control *s, UINT32 *reason) {
    // A second read of this fixture clears the original request.
    if (mode_reads++) {
        trace("MODE_REREAD");
        *reason=0;
        return EFI_SUCCESS;
    }
    *reason=test==18 ? 2 : test==19 ? 1 : test==21 ? 255 : 0;
    return test==20 ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

static EFI_STATUS EFIAPI mutate(Control *s, UINT8 i) {
    trace("MUTATION");
    return EFI_ACCESS_DENIED;
}

static EFI_STATUS EFIAPI loaded(Control *s, const VOID *image) {
    trace("MUTATION");
    return EFI_ACCESS_DENIED;
}

static EFI_STATUS stock(void) {
    if (mode_reads!=initial_reads || (test==18 && original_mode!=2) ||
        (test==19 && original_mode!=1) || (test==20 && original_status!=EFI_DEVICE_ERROR) ||
        (test==21 && original_mode!=255))
        trace("MODE_LOST");
    trace(returned++ ? "RECURSED" : "STOCK");
    return EFI_SUCCESS;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image,EFI_SYSTEM_TABLE *st) {
    UefiInit(image,st);
    trace("BEGIN");
    EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    OABL_BUFFER buf={0};
    if (!li || read_file(li->DeviceHandle,"\\intent",4,&buf)!=EFI_SUCCESS ||
        buf.Len!=4 || buf.Data[0]>1) return EFI_INVALID_PARAMETER;
    first=buf.Data[0];
    UINT8 ordinary=buf.Data[1],board=buf.Data[2];
    test=buf.Data[3];
    BufferFree(&buf);
    if (test==17) first^=1;
    for (unsigned i=0;i<2;i++)
        sample[i]=(ControlSlot){.suffix='a'+i,.priority=(i==first ? 3 : 2),
                     .tries=0,.successful=(i==first || first==1)};
    if (test==1 || test==26) {
        sample[first].successful=0;
        sample[first].tries=7;
    }
    Control ctl={0x10001,count,info,active,mutate,mode,loaded};
    switch (test) {
        case 2: ctl.revision=0x10000;break;
        case 5: ctl.revision=9;break;
        case 6: ctl.revision=0x100010001ull;break;
        case 11: sample[0].suffix='x';break;
        case 12: sample[1].suffix='a';break;
        case 13: sample[first].successful=2;break;
        case 14: sample[first^1].priority=4;sample[first^1].successful=1;break;
        case 23: ctl.current=NULL;break;
        case 24: sample[first^1].priority=3;sample[first^1].successful=1;break;
        case 25: sample[first].successful=0;sample[first].tries=0;break;
    }
    unsigned providers=test==3 ? 0 : test==4 ? 2 : 1;
    EFI_HANDLE handles[2]={0};
    for (unsigned i=0;i<providers;i++) {
        if (gBS->InstallProtocolInterface(&handles[i],&control_guid,EFI_NATIVE_INTERFACE,&ctl)!=EFI_SUCCESS)
            return EFI_DEVICE_ERROR;
    }
    EFI_HANDLE src=metadata_volume(test==22 ? test_map.abl[0] : test_map.efisp,NULL);
    // The original caller owns and retains any clear-on-read value for stock().
    original_status=EFI_UNSUPPORTED;
    original_mode=~(UINT32)0;
    if (providers==1 && (ctl.revision>>16)==1 && ctl.hardware_mode)
        original_status=ctl.hardware_mode(&ctl,&original_mode);
    initial_reads=mode_reads;
    OriginalMode captured={&ctl,original_status,original_mode};
    EFI_STATUS rc=route_from_control(&test_map,src,ordinary,board,&captured,stock);
    for (unsigned i=0;i<providers;i++)
        if (gBS->UninstallProtocolInterface(handles[i],&control_guid,&ctl)!=EFI_SUCCESS)
            trace("BAD_CLEANUP");
    if (returned!=1 || rc!=EFI_SUCCESS) trace("RETURN_COUNT");
    trace("CONTROL_CLOSED");
    trace("END");
    return rc;
}
