/* TB323FU raw-buffer handoff. Firmware remains responsible for authorizing
 * this application. The signed readback binds its contents, not its origin. */
#include "reset.h"
#include "console.h"
#include "tb_profile.h"

#define SOURCE_BYTES (3U*1024*1024)
#define PAGE_BYTES 4096U
#define SIGNED_BYTES (SOURCE_BYTES-64U)
#define FOOTER (SIGNED_BYTES-8U)
static BOOLEAN entered, yielded;

static BOOLEAN expected_parent(EFI_HANDLE handle,EFI_SYSTEM_TABLE *st) {
    EFI_LOADED_IMAGE_PROTOCOL *p=GetProtocol(handle,&gEfiLoadedImageProtocolGuid);
    if (!p || !p->ImageBase || p->SystemTable!=st || p->ImageCodeType!=EfiLoaderCode ||
        p->ImageSize!=parent_size || !parent_span || parent_start>=parent_size ||
        parent_span>parent_size-parent_start) return FALSE;
    UINT8 hash[32];
    Sha256((UINT8 *)p->ImageBase+parent_start,parent_span,hash);
    return !CompareMem(hash,parent_pin,sizeof hash);
}

// Parse only the signed fixed-layout ARM64 application profile. Compare all
// immutable mapped sections, not the on-disk file against a relocated image.
static UINT16 le16(const UINT8 *p) {return p[0]|(UINT16)p[1]<<8;}
static UINT64 le64(const UINT8 *p) {
    return (UINT64)ReadLe32(p)|((UINT64)ReadLe32(p+4)<<32);
}

// The PE linker emits DIR64 fixups for the GPT binding pointers in .rdata.
// Apply only those fixups to the authenticated private copy, never to live code.
static BOOLEAN relocate_data(UINT8 *raw,UINT32 pe,UINT32 size,UINT64 base) {
    UINT8 *table=raw+pe+264;
    UINT8 *data=table+40, *reloc=table+120;
    UINT32 drva=ReadLe32(data+12),dlen=ReadLe32(data+8),pos=ReadLe32(data+20);
    UINT32 bytes=ReadLe32(raw+pe+24+112+5*8+4),off=ReadLe32(reloc+20);
    if (CompareMem(data,".rdata\0\0",8) || CompareMem(reloc,".reloc\0\0",8) ||
        (ReadLe32(data+36)&0xa2000000U) || drva>=size || dlen>size-drva ||
        dlen>ReadLe32(data+16) || pos>FOOTER || dlen>FOOTER-pos ||
        ReadLe32(raw+pe+24+112+5*8)!=ReadLe32(reloc+12) || !bytes ||
        bytes>ReadLe32(reloc+8) || bytes>ReadLe32(reloc+16) || off>FOOTER || bytes>FOOTER-off ||
        pos<pe+264+4*40 || pos+dlen>off) return FALSE;
    UINT64 preferred=le64(raw+pe+24+24);
    UINT32 last=drva;
    while (bytes) {
        if (bytes<8) return FALSE;
        UINT32 page=ReadLe32(raw+off),block=ReadLe32(raw+off+4);
        if ((page&4095) || page>=size || block<8 || (block&3) || block>bytes) return FALSE;
        for (UINTN i=8;i<block;i+=2) {
            UINT16 item=le16(raw+off+i);
            if (!item) continue;
            UINT32 target=page+(item&4095);
            if (item>>12!=10 || target<last || (target&7) || target+8>drva+dlen) return FALSE;
            UINT8 *ptr=raw+pos+(target-drva);
            UINT64 rva=le64(ptr)-preferred;
            if (rva>=size) return FALSE;
            UINT64 fixed=base+rva;
            CopyMem(ptr,&fixed,8);
            last=target+8;
        }
        bytes-=block;
        off+=block;
    }
    return TRUE;
}

static BOOLEAN matches(UINT8 *raw,const EFI_LOADED_IMAGE_PROTOCOL *self) {
    if (CompareMem(raw+FOOTER,"FABLR411",8) ||
        crypto_ed25519_check(raw+SIGNED_BYTES,entry_key,raw,SIGNED_BYTES) ||
        CompareMem(raw,"MZ",2)) return FALSE;
    UINT32 pe=ReadLe32(raw+60);
    if (pe>4096-264 || CompareMem(raw+pe,"PE\0\0",4) || le16(raw+pe+4)!=0xaa64 ||
        le16(raw+pe+20)!=240 || le16(raw+pe+24)!=0x20b || le16(raw+pe+92)!=10) return FALSE;
    UINT32 size=ReadLe32(raw+pe+80), entry=ReadLe32(raw+pe+40);
    UINTN count=le16(raw+pe+6);
    if (count!=4 || size!=self->ImageSize || !size || size>SOURCE_BYTES || !self->ImageBase ||
        !relocate_data(raw,pe,size,(UINTN)self->ImageBase)) return FALSE;
    UINTN prior=0;
    BOOLEAN code=FALSE;
    for (UINTN i=0;i<count;i++) {
        const UINT8 *s=raw+pe+264+40*i;
        UINT32 len=ReadLe32(s+8),rva=ReadLe32(s+12),bytes=ReadLe32(s+16),pos=ReadLe32(s+20);
        UINT32 flags=ReadLe32(s+36);
        if (rva<prior || rva>=size || len>size-rva || pos>FOOTER || bytes>FOOTER-pos) return FALSE;
        prior=(UINTN)rva+len;
        if (flags&0x20000000U) {
            if (code || CompareMem(s,".text\0\0\0",8) || (flags&0x82000000U) ||
                entry<rva || entry-rva>=len) return FALSE;
            code=TRUE;
        }
        if (!(flags&0x82000000U) && (len>bytes || CompareMem(raw+pos,(UINT8 *)self->ImageBase+rva,len)))
            return FALSE;
    }
    return code;
}

static EFI_HANDLE source_for(const EFI_LOADED_IMAGE_PROTOCOL *self) {
    EFI_HANDLE h=metadata_volume(board_map.efisp,NULL);
    EFI_BLOCK_IO_PROTOCOL *io=h?GetProtocol(h,&gEfiBlockIoProtocolGuid):NULL;
    if (!io || !io->ReadBlocks || !io->Media || !io->Media->MediaPresent ||
        io->Media->RemovableMedia || !io->Media->LogicalPartition || io->Media->BlockSize!=PAGE_BYTES ||
        io->Media->LastBlock!=SOURCE_BYTES/PAGE_BYTES-1) return NULL;
    UINT32 align=io->Media->IoAlign, id=io->Media->MediaId;
    EFI_PHYSICAL_ADDRESS pages=0;
    if (align>PAGE_BYTES || (align && (align&(align-1))) ||
        gBS->AllocatePages(AllocateAnyPages,EfiLoaderData,SOURCE_BYTES/PAGE_BYTES,&pages)) return NULL;
    UINT8 *buf=(UINT8 *)(UINTN)pages;
    BOOLEAN ok=io->ReadBlocks(io,id,0,SOURCE_BYTES,buf)==EFI_SUCCESS &&
               io->Media->MediaId==id && matches(buf,self);
    if (gBS->FreePages(pages,SOURCE_BYTES/PAGE_BYTES)) ok=FALSE;
    return ok?h:NULL;
}

// Read the GPT snapshot only. Android's retry counters and selection stay
// with the waiting ABL. Never try to repair or switch an ambiguous pair.
static BOOLEAN current_slot(EFI_HANDLE source,UINT8 *slot) {
    unsigned active=0;
    for (UINT8 i=0;i<2;i++) {
        UINT64 boot,abl;
        EFI_HANDLE b=metadata_volume(board_map.boot[i],&boot);
        EFI_HANDLE a=metadata_volume(board_map.abl[i],&abl);
        if (!same_disk(source,b) || !same_disk(source,a)) return FALSE;
        UINT8 flags=boot>>48, loader=abl>>48;
        if ((flags^loader)&4) return FALSE;
        if (flags&4) {
            if (!(flags&3) || ((flags|loader)&128)) return FALSE;
            *slot=i;
            active++;
        }
    }
    return active==1;
}

static BOOLEAN ordinary_reset(void) {
    EFI_HANDLE *list=NULL;
    UINTN count=LocateHandles(&reason_guid,&list);
    Reason *r=count==1 && list?GetProtocol(list[0],&reason_guid):NULL;
    if (list && gBS->FreePool(list)) return FALSE;
    UINT32 value=~0U;
    return r && r->revision==0x10002 && r->get &&
           r->get(r,&value,NULL,NULL)==EFI_SUCCESS && value==0;
}

static EFI_STATUS finish(void) {
    if (yielded) return EFI_ALREADY_STARTED;
    yielded=TRUE;
    trace("YIELD");
    return EFI_SUCCESS;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    if (!image || !st || !st->BootServices) return EFI_INVALID_PARAMETER;
    if (entered) return EFI_ALREADY_STARTED;
    entered=TRUE;
    UefiInit(image,st);
    EFI_LOADED_IMAGE_PROTOCOL *self=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    if (!self || !self->ParentHandle || self->ParentHandle==image || self->DeviceHandle ||
        self->FilePath || self->SystemTable!=st || self->ImageCodeType!=EfiLoaderCode ||
        self->LoadOptions || self->LoadOptionsSize) {
        trace("ENTRY_UNBOUND");return EFI_UNSUPPORTED;
    }
    if (!expected_parent(self->ParentHandle,st)) {trace("PARENT_DENIED");return EFI_UNSUPPORTED;}
    EFI_HANDLE source=source_for(self);
    if (!source) {trace("SOURCE_DENIED");return EFI_UNSUPPORTED;}
    UINT8 slot=0;
    if (!current_slot(source,&slot)) {trace("SLOT_UNKNOWN");return EFI_UNSUPPORTED;}
    if (!tb323fu_input_idle(st)) {
        trace("KEY_PRIORITY");return EFI_UNSUPPORTED;
    }
    if (!ordinary_reset()) {trace("MODE_PRIORITY");return EFI_UNSUPPORTED;}
    trace("ENTRY_BOUND");
    BootContext ctx={source,slot,1,1};
    EFI_STATUS result=route_from_efi(&board_map,&ctx,finish);
    return result==EFI_SUCCESS && yielded?EFI_SUCCESS:EFI_ABORTED;
}
