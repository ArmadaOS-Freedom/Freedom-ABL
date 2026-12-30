// SPDX-License-Identifier: GPL-3.0-only
// Linux selection, after the UI and USB controller have released their memory.
// All file buffers are private loader data. The return code is local to FABL.
#pragma once
#include "Core/BootEntry.h"
static const char *deferred_result="not_applicable";
const char *freedom_deferred_report(void) { return deferred_result; }
extern BOOLEAN native_banks(RamPartitionEntry banks[64],UINT32 *);

typedef struct {
    EFI_BLOCK_IO_PROTOCOL *io;
    UINT32 media,reads;
    BOOLEAN failed;
} NativeIO;

static int native_read(void *ctx,uint64_t first,uint32_t count,void *buf) {
    NativeIO *r=ctx;
    if (r->failed || first>0xffffffffULL || !disk_ok(r->io) ||
        r->io->Media->MediaId!=r->media || r->reads>=16384 ||
        !read_span(r->io,r->media,buf,(Span){(UINT32)first,count})) {
        r->failed=TRUE;
        return -1;
    }
    r->reads++;
    return 0;
}

#define PIN(path,name) {path,file_##name.bytes,file_##name.sha256}
#ifdef FABL_CURRENT_13
#define NATIVE_SOURCE "/armada/boot/"
#else
#define NATIVE_SOURCE "/armada/recovery/"
#endif

// The first projection already excludes all board reservations. The second
// may only shrink it. A loader descriptor can include unrelated allocations.
static BOOLEAN final_projection(const EFI_MEMORY_DESCRIPTOR *map,UINTN count,
                                const DiskHold *hold,RamReg *ram,const char **detail) {
#define FAIL_MEMORY(reason) do {if (detail) *detail="ARM64_BOOT_MEMORY_" reason;return FALSE;} while (0)
    if (!count || !hold->count || hold->count>2 || !hold->ram_ranges) FAIL_MEMORY("INPUT");
    UINT64 received[2]={0};
    UINTN first=hold->count==2 && hold->area[1].start<hold->area[0].start;
    for (UINTN i=0;i<count;i++) {
        const EFI_MEMORY_DESCRIPTOR *p=map+i;
        if ((p->Type!=EfiConventionalMemory && p->Type!=EfiLoaderData &&
             !(hold->kernel_code && p->Type==EfiLoaderCode)) ||
            (p->Attribute&(EFI_MEMORY_RUNTIME|EFI_MEMORY_SP))) continue;
        UINT64 start=p->PhysicalStart,end=start+(p->NumberOfPages<<12);
        for (UINTN j=0;j<hold->ram_ranges;j++) {
            UINT64 lo=fdt64_to_cpu(hold->initial.cells[j*2]);
            UINT64 hi=lo+fdt64_to_cpu(hold->initial.cells[j*2+1]);
            if (lo>=end) break;
            if (hi<=start) continue;
            if (lo<start) lo=start;
            if (hi>end) hi=end;
            if (p->Type==EfiConventionalMemory) {
                if (!add_ram(ram,lo,hi)) FAIL_MEMORY("RAM");
                continue;
            }
            for (UINTN k=0;k<hold->count;k++) {
                UINTN idx=k^first;
                UINT64 a=hold->area[idx].start,b=a+hold->area[idx].bytes;
                if (a<lo) a=lo;
                if (b>hi) b=hi;
                if (a>=b) continue;
                // XP is cleared when fabl_enter_linux disables the MMU;
                // WP is a cache/capability bit in UEFI 2.5+, not RO protection.
#define FAIL_PAGE(reason) do {if (detail) *detail=idx?"ARM64_BOOT_MEMORY_DATA_" reason:"ARM64_BOOT_MEMORY_CODE_" reason;return FALSE;} while (0)
                if (hold->kernel_code) {
                    if (p->Type!=(idx?EfiLoaderData:EfiLoaderCode)) FAIL_PAGE("TYPE");
                    if (!(p->Attribute&EFI_MEMORY_WB)) FAIL_PAGE("WB");
                    if (p->Attribute&EFI_MEMORY_RO) FAIL_PAGE("RO");
                    if (p->Attribute&EFI_MEMORY_RP) FAIL_PAGE("RP");
                }
#undef FAIL_PAGE
                if (!add_ram(ram,a,b)) FAIL_MEMORY("MERGE");
                received[idx]+=b-a;
            }
        }
    }
    for (UINTN i=0;i<hold->count;i++)
        if (received[i]!=hold->area[i].bytes) FAIL_MEMORY("SPAN");
    if (!ram->len) FAIL_MEMORY("EMPTY");
    return TRUE;
#undef FAIL_MEMORY
}

// This must also work after a stale ExitBootServices key. No pool calls.
static BOOLEAN project_tree(const OABL_BUFFER *dt,UINT8 *scratch,DiskHold *hold,
                            VOID *tree,UINTN *map_key) {
    const UINTN cap=dt->Len+4096;
    if (cap>256*1024 || cap>FABL_DISK_SCRATCH-MAP_BYTES) return FALSE;
    UINTN n=read_map_key(scratch,map_key);
    RamReg ram={0};
    if (!final_projection((EFI_MEMORY_DESCRIPTOR *)scratch,n,hold,&ram,NULL)) return FALSE;
    ZeroMem(tree,cap);
    CopyMem(tree,dt->Data,dt->Len);
    fdt_set_totalsize(tree,(UINT32)cap);
    int mem=fdt_path_offset(tree,"/memory");
    UINT64 base=hold->area[0].start;
    UINT64 rd=hold->count==2?hold->area[1].start:base+((native_image_bytes+65535)&~65535ULL);
    if (mem<0 || fdt_setprop(tree,mem,"reg",ram.cells,ram.len) ||
        fabl_native_initrd(tree,cap,base,native_image_bytes,rd,file_ramdisk.bytes)!='P') return FALSE;
    int chosen=fdt_path_offset(tree,"/chosen"),a=0,b=0;
    if (chosen<0 || fdt_setprop(tree,chosen,"bootargs",disk_arguments,sizeof disk_arguments) ||
        fdt_setprop(tree,chosen,"armada,boot-source","armada_boot",sizeof "armada_boot")) return FALSE;
#ifdef FABL_NATIVE_BOOT
    if (hold->kernel_code) {
#ifndef FABL_CURRENT_13
        // Identify the recovery entry, without advertising update/rollback support.
        if (fdt_setprop(tree,chosen,"armada,boot-recovery","",1)) return FALSE;
#endif
        if (fdt_pack(tree)) return FALSE;
        chosen=fdt_path_offset(tree,"/chosen");
    }
#endif
    if (chosen<0 || fdt_check_header(tree) ||
        !property_is(tree,chosen,"armada,release-commit",expected_commit,sizeof expected_commit) ||
        !property_is(tree,chosen,"armada,root-medium","internal",sizeof "internal") ||
        !property_is(tree,chosen,"armada,boot-stage","os",sizeof "os") ||
        !property_is(tree,chosen,"bootargs",disk_arguments,sizeof disk_arguments) ||
        !property_is(tree,chosen,"armada,boot-source","armada_boot",sizeof "armada_boot") ||
        !property_is(tree,fdt_path_offset(tree,"/memory"),"reg",ram.cells,ram.len)) return FALSE;
    const VOID *old=reserved_bytes(dt->Data,&a),*current=reserved_bytes(tree,&b);
    if (!old || !current || a!=b || CompareMem(old,current,a)) return FALSE;
    hold->final_ranges=ram.len/16;
    hold->final_bytes=0;
    for (UINTN i=0;i<hold->final_ranges;i++)
        hold->final_bytes+=fdt64_to_cpu(ram.cells[2*i+1]);
    return hold->final_bytes<=hold->ram_bytes;
}

static void disk_summary(UINT32 reads,UINT32 count,BOOLEAN checked,UINT16 held_units,
                         const DiskHold *hold) {
    const char hex[]="0123456789abcdef";
    char s[]="v3/" SELECTED_BLS "/0000/00/-/-/-/-/000000000/000000000/000000000/-000000";
    _Static_assert(sizeof s<=60,"USB status overflow");
    for (int i=0;i<4;i++) s[9-i]=hex[(reads>>(4*i))&15];
    s[11]=hex[(count>>4)&15];
    s[12]=hex[count&15];
    s[14]=checked?'V':'-';
    s[16]=arm64_layout;
    s[18]=arm64_pages;
    s[20]=arm64_classic;
    const UINT64 amounts[]={coverage.examined,coverage.runtime_gap,coverage.reserved_gap};
    // Keep the 59-byte wire limit. Use page counts only if lossless.
    BOOLEAN compact=held_units && hold->ram_ranges && hold->ram_ranges<=64 &&
        hold->ram_bytes<(1ULL<<36) && coverage.examined<(1ULL<<36) &&
        !((amounts[0]|amounts[1]|amounts[2]|hold->ram_bytes)&4095);
    int width=compact?6:9,pos=22;
    for (UINTN i=0;i<3;i++) {
        UINT64 value=compact?amounts[i]>>12:amounts[i];
        for (int j=width-1;j>=0;j--) s[pos++]=hex[(value>>(4*j))&15];
        s[pos++]='/';
    }
    if (compact) {
        s[1]='4';
        s[pos++]=hex[hold->ram_ranges>>4];
        s[pos++]=hex[hold->ram_ranges&15];
        for (int j=5;j>=0;j--) s[pos++]=hex[(hold->ram_bytes>>(12+4*j))&15];
    }
    s[52]=held_units?'H':'-';
    for (int j=0;j<3;j++) {
        s[55-j]=hex[(arm64_low_mib>>(4*j))&15];
        s[58-j]=hex[(held_units>>(4*j))&15];
    }
    if (compact && hold->final_ranges) {
        // v5 keeps the v4 counters and tail, omitting eight separators.
        char v[]="v5/00000000----/000000000000000000/0000000000000000/H000000";
        _Static_assert(sizeof v==sizeof s,"v5 USB status overflow");
        CopyMem(v+3,s+3,2);
        CopyMem(v+5,s+6,4);
        CopyMem(v+9,s+11,2);
        for (int i=0;i<4;i++) v[11+i]=s[14+2*i];
        for (int i=0;i<3;i++) CopyMem(v+16+i*6,s+22+i*7,6);
        CopyMem(v+35,s+43,8);
        v[43]=hex[hold->final_ranges>>4];
        v[44]=hex[hold->final_ranges&15];
        for (int j=0;j<6;j++) v[50-j]=hex[(hold->final_bytes>>(12+4*j))&15];
        CopyMem(v+52,s+52,7);
        CopyMem(s,v,sizeof v);
    }
    CopyMem(freedom_native_report,s,sizeof s);
}

#ifdef FABL_NATIVE_BOOT
#include "native_boot.h"
#endif

EFI_STATUS start_measured_freedom(void) {
    deferred_result="not_applicable";
    CopyMem(freedom_native_report,"none",sizeof "none");
    arm64_layout=arm64_pages=arm64_classic='-';
    arm64_low_mib=arm64_high_mib=0;
    ZeroMem(&coverage,sizeof coverage);
    DiskHold hold={0};
    OABL_BUFFER board={0};
    UINT16 units=0;
    EFI_HANDLE bh=metadata_volume(&part_ARMADA_BOOT,NULL);
    EFI_HANDLE rh=metadata_volume(&part_ARMADA_ROOT,NULL);
    if (!bh || !rh || !same_disk(bh,rh) || !on_provisioned_disk(bh,&anchor_part)) {
        trace("ARM64_DEVICE");
        return EFI_NOT_FOUND;
    }
    EFI_BLOCK_IO_PROTOCOL *disk=GetProtocol(bh,&gEfiBlockIoProtocolGuid);
    EFI_BLOCK_IO_PROTOCOL *root=GetProtocol(rh,&gEfiBlockIoProtocolGuid);
    if (!matching_volumes(disk,root)) {trace("ARM64_UUID");return EFI_NO_MEDIA;}
    NativeIO io={disk,disk->Media->MediaId,0,FALSE};
    const UINT32 root_id=root->Media->MediaId;
    BLS_TYPE1 bls={0};
    OABL_BUFFER entry={0};
    UINT32 count=0;
    BOOLEAN checked=FALSE;
    const char *stage="ARM64_PROFILE";
    EFI_STATUS rc=EFI_SECURITY_VIOLATION;
    EFI_PHYSICAL_ADDRESS addr[4]={0};
    const UINTN sizes[]={FABL_DISK_SCRATCH,file_kernel.bytes,file_ramdisk.bytes,file_board.bytes};
    UINTN used=0;
    if (!get_file(disk,io.media,&file_bls,&entry) || !selected_entry(&entry,&bls) ||
        !bound_file(disk,io.media,&file_binding) || !bound_file(disk,io.media,&file_signature) ||
        !bound_file(disk,io.media,&file_manifest) || !get_file(disk,io.media,&file_board,&board)
#ifdef FABL_CURRENT_13
        || !bound_file(disk,io.media,&file_pending) || !bound_file(disk,io.media,&file_finished)
#endif
        ) goto finish;
    trace("LINUX_BLS" SELECTED_BLS "_OK");
    DiskPin pins[]={
        PIN("/loader/entries/ostree-" SELECTED_BLS ".conf",bls),
#ifdef FABL_CURRENT_13
        PIN("/armada/pending-switch.json",pending),
        PIN("/armada/finished-switch.json",finished),
#endif
    };
    DiskSource source={
        .context=&io,.read=native_read,.blocks=part_ARMADA_BOOT.blocks,
        .uuid=boot_uuid,.root_uuid=root_uuid,.commit=expected_commit,
        .signed_args=expected_board_args,.expected_args=native_arguments,
#ifndef FABL_CURRENT_13
        .recovery=1,
#endif
        .manifest=PIN(NATIVE_SOURCE "TB323FU/manifest.bin",manifest),
        .signature=PIN(NATIVE_SOURCE "TB323FU/manifest.sig",signature),
        .binding=PIN(NATIVE_SOURCE "binding.bin",binding),.kernel=PIN(expected_kernel,kernel),
        .initrd=PIN(expected_initrd,ramdisk),.board=PIN(NULL,board),
        .metadata=pins,.count=sizeof pins/sizeof *pins
    };
    // Pin the immutable board tree first. Keep the low space out of the
    // firmware's general data allocator until both file copies match.
    RamPartitionEntry banks[64];
    UINT32 n=0;
    if (!native_banks(banks,&n)) {stage="ARM64_RAM";rc=EFI_NOT_FOUND;goto finish;}
    char tree_status=check_ram_tree(&board,banks,n,&count,&hold);
    if (tree_status!='T' || count!=24) {stage="ARM64_BOARD";goto finish;}
    if (arm64_pages=='F') {stage="ARM64_RELEASE";rc=EFI_DEVICE_ERROR;goto finish;}
    if ((arm64_layout!='C' && arm64_layout!='S') || arm64_pages!='P' ||
        hold.count!=(arm64_layout=='C'?1u:2u)) {
        stage="ARM64_LAYOUT";rc=EFI_OUT_OF_RESOURCES;goto finish;
    }
    for (;used<4;used++) {
        if (gBS->AllocatePages(AllocateAnyPages,EfiLoaderData,EFI_SIZE_TO_PAGES(sizes[used]),
                              &addr[used])!=EFI_SUCCESS) {
            stage="ARM64_NO_SCRATCH";rc=EFI_OUT_OF_RESOURCES;goto finish;
        }
    }
    DiskBuffers buffers={.scratch=(VOID *)(UINTN)addr[0],.kernel=(VOID *)(UINTN)addr[1],
                         .initrd=(VOID *)(UINTN)addr[2],.board=(VOID *)(UINTN)addr[3]};
    stage=fabl_disk_read(&source,&buffers);
    if (io.failed) {stage="ARM64_IO";rc=EFI_DEVICE_ERROR;goto finish;}
    if (stage) goto finish;
    OABL_BUFFER dt={.Data=buffers.board,.Len=file_board.bytes,.Cap=EFI_PAGES_TO_SIZE(EFI_SIZE_TO_PAGES(file_board.bytes))};
    if (!disk_tree_ok(&dt)) {stage="ARM64_BOARD";goto finish;}
    if (dt.Len!=board.Len || CompareMem(dt.Data,board.Data,dt.Len)) {
        stage="ARM64_BOARD";goto finish;
    }
    checked=TRUE;
    if (!project_tree(&dt,buffers.scratch,&hold,(UINT8 *)buffers.scratch+MAP_BYTES,NULL)) {
        stage="ARM64_FINAL_MAP";rc=EFI_DEVICE_ERROR;goto finish;
    }
    for (UINTN i=0;i<hold.count;i++) units+=(UINT16)(hold.area[i].bytes>>16);
#ifdef FABL_NATIVE_BOOT
    if (disk_ok(disk) && disk_ok(root) && disk->Media->MediaId==io.media &&
        root->Media->MediaId==root_id)
        rc=boot_authenticated(&buffers,&dt,&hold,&stage);
    else rc=EFI_MEDIA_CHANGED;
#else
    stage="ARM64_DATA_CHECKED";
    rc=EFI_NOT_READY;
#endif
finish:
    if (!disk_ok(disk) || !disk_ok(root) || disk->Media->MediaId!=io.media ||
        root->Media->MediaId!=root_id) {stage="ARM64_MEDIA_CHANGED";rc=EFI_MEDIA_CHANGED;checked=FALSE;}
    while (used) {
        used--;
        if (gBS->FreePages(addr[used],EFI_SIZE_TO_PAGES(sizes[used]))!=EFI_SUCCESS) {
            stage="ARM64_RELEASE";rc=EFI_DEVICE_ERROR;units=0;
        }
    }
    if (!release_pages(&hold)) {
        arm64_pages='F';stage="ARM64_RELEASE";rc=EFI_DEVICE_ERROR;
    }
    release(&board);
    BlsType1Free(&bls);
    release(&entry);
    disk_summary(io.reads,count,checked,checked && arm64_pages=='P'?units:0,&hold);
    trace(stage);
    return rc;
}
#undef NATIVE_SOURCE
#undef PIN
