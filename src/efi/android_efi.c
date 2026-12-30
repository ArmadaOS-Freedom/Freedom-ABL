#include "android_efi.h"
#include "bindings.h"

static BOOLEAN read_misc(EFI_HANDLE misc, StateSample *s) {
    EFI_BLOCK_IO_PROTOCOL *io=GetProtocol(misc,&gEfiBlockIoProtocolGuid);
    if (!io || !io->ReadBlocks || !io->Media || io->Media->BlockSize!=4096 ||
        io->Media->LastBlock<8 || !io->Media->MediaPresent) return FALSE;
    UINT32 align=io->Media->IoAlign;
    if (align>4096 || (align && (align&(align-1)))) return FALSE;
    EFI_PHYSICAL_ADDRESS page=0;
    if (gBS->AllocatePages(AllocateAnyPages,EfiLoaderData,1,&page)!=EFI_SUCCESS) return FALSE;
    UINT8 *buf=(UINT8 *)(UINTN)page;
    UINT32 id=io->Media->MediaId;
    EFI_STATUS rc=io->ReadBlocks(io,id,0,4096,buf);
    if (rc==EFI_SUCCESS) {
        CopyMem(s->command,buf,sizeof s->command);
        rc=io->ReadBlocks(io,id,8,4096,buf);
        if (rc==EFI_SUCCESS) CopyMem(s->virtual_ab,buf,sizeof s->virtual_ab);
    }
    ZeroMem(buf,4096);
    EFI_STATUS released=gBS->FreePages(page,1);
    return released==EFI_SUCCESS && rc==EFI_SUCCESS && io->Media->MediaId==id;
}

static enum StockState observe(const AndroidMap *map,const BootContext *ctx) {
    if (!map || !ctx || !ctx->source || ctx->current_slot>1 ||
        ctx->ordinary!=1 || ctx->board_matches!=1 ||
        metadata_volume(map->efisp,NULL)!=ctx->source) return STOCK_UNKNOWN;
    StateSample s={.active=ctx->current_slot,.ordinary=ctx->ordinary};
    for (unsigned i=0;i<2;i++) {
        UINT64 boot=0,abl=0;
        EFI_HANDLE k=metadata_volume(map->boot[i],&boot);
        EFI_HANDLE a=metadata_volume(map->abl[i],&abl);
        if (!same_disk(ctx->source,k) || !same_disk(ctx->source,a)) return STOCK_UNKNOWN;
        s.boot[i]=boot;
        s.abl[i]=abl;
    }
    EFI_HANDLE misc=metadata_volume(map->misc,NULL);
    if (!misc || !on_provisioned_disk(misc,&anchor_part) || !read_misc(misc,&s))
        return STOCK_UNKNOWN;
    return android_state(&s);
}

EFI_STATUS route_from_efi(const AndroidMap *map,const BootContext *ctx,EFI_STATUS (*stock)(void)) {
    Handoff args={0};
    enum StockState state=observe(map,ctx);
    switch (state) {
        case STOCK_NORMAL: trace("NORMAL"); break;
        case STOCK_UNCONFIRMED: trace("PENDING"); break;
        case STOCK_MERGING: trace("SNAPSHOT"); break;
        case STOCK_RECOVERY: trace("SPECIAL_REQUEST"); break;
        default: trace("UNRESOLVED"); break;
    }
    args.request=(Request){.stock=state,.selected=3,.settings_valid=1,
                          .board_matches=ctx && ctx->board_matches==1};
    return dispatch(&args,stock);
}
