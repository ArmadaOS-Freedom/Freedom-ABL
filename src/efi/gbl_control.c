#include "gbl_control.h"

EFI_GUID control_guid={0xd382db1b,0x9ac2,0x11f0,{0x84,0xc7,0x04,0x7b,0xcb,0xa9,0x60,0x19}};

static Control *unique_control(void) {
    EFI_HANDLE *handles=NULL;
    UINTN count=LocateHandles(&control_guid,&handles);
    Control *p=count==1 && handles ? GetProtocol(handles[0],&control_guid) : NULL;
    if (handles) gBS->FreePool(handles);
    if (!p || (p->revision>>16)!=1 || !p->count || !p->info || !p->current || !p->hardware_mode)
        return NULL;
    return p;
}

static BOOLEAN controller_state(const AndroidMap *map,BootContext *ctx,const OriginalMode *captured) {
    if (!map || !ctx->source || ctx->ordinary!=1 || ctx->board_matches!=1 ||
        metadata_volume(map->efisp,NULL)!=ctx->source) return FALSE;
    Control *control=unique_control();
    if (!control || !captured || captured->provider!=control ||
        captured->status!=EFI_SUCCESS || captured->value!=0) return FALSE;
    UINT8 count=0;
    ControlSlot current={0}, slots[2]={{0}}, again={0};
    if (control->count(control,&count)!=EFI_SUCCESS || count!=2 ||
        control->current(control,&current)!=EFI_SUCCESS) return FALSE;
    // The two Android OS slots and their suffixes are fixed by the provisioned map.
    // ABL and boot metadata, BCB, and snapshot state are also checked by observe().
    for (UINT8 i=0;i<2;i++) {
        if (control->info(control,i,&slots[i])!=EFI_SUCCESS ||
            slots[i].suffix!=(UINT32)('a'+i) || slots[i].successful>1) return FALSE;
    }
    if (current.suffix!='a' && current.suffix!='b') return FALSE;
    UINT8 a=(UINT8)(current.suffix-'a');
    ControlSlot *other=&slots[a^1];
    if (CompareMem(&current,&slots[a],sizeof current) ||
        (!current.successful && !current.tries) || !current.priority ||
        ((other->successful || other->tries) && other->priority>=current.priority)) return FALSE;
    UINT64 attributes=0;
    EFI_HANDLE boot=metadata_volume(map->boot[a],&attributes);
    if (!same_disk(ctx->source,boot)) return FALSE;
    UINT8 flags=(UINT8)(attributes>>48);
    if (!(flags&4) || (flags&128) || ((flags>>6)&1)!=current.successful) return FALSE;
    if (control->current(control,&again)!=EFI_SUCCESS ||
        CompareMem(&current,&again,sizeof current) || control!=unique_control()) return FALSE;
    ctx->current_slot=a;
    return TRUE;
}

EFI_STATUS route_from_control(const AndroidMap *map,EFI_HANDLE origin,UINT8 ordinary,
                              UINT8 board_matches,const OriginalMode *captured,
                              EFI_STATUS (*stock)(void)) {
    if (!stock) return EFI_INVALID_PARAMETER;
    BootContext ctx={origin,255,ordinary,board_matches};
    if (!controller_state(map,&ctx,captured)) {
        trace("CONTROL_DENIED");
        return route_from_efi(map,NULL,stock);
    }
    trace("CONTROL_READ");
    return route_from_efi(map,&ctx,stock);
}
