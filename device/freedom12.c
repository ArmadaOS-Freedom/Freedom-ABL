// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional internal boot, for one measured pre-migration TB323FU only.
#include "efi/firmware.h"
#include "efi/android_efi.h"
#include "bindings.h"
#include "Core/Bls.h"
#include <libfdt.h>
#include <Protocol/EFIRamPartition.h>

typedef struct { UINT32 block, count; } Span;
typedef struct { UINT32 bytes; UINT8 sha256[32]; Span spans[2]; } FileRef;
#include "freedom_profile.h"
#ifdef FABL_NATIVE_DISK
#include "native_disk.h"
#else
#include "ext4_payload.h"
#include "image_report_efi.h"
extern BOOLEAN linux_loader_returned(void);

#if defined(FABL_CURRENT_13) != defined(FABL_TB323FU_FILE13)
#error File boot requires the measured BLS 13 profile
#endif
#ifdef FABL_TB323FU_FILE13
#include "file_boot.h"
#endif
#endif

#ifdef FABL_CURRENT_13
#define SELECTED_BLS "13"
#define DISK_DIR "\\armada\\boot\\"
#else
#define SELECTED_BLS "12"
#define DISK_DIR "\\armada\\recovery\\"
#endif
// Report the compiled selection even when the old switch is still pending.
const char freedom_log_line[]="Linux: internal BLS " SELECTED_BLS " (EXT4)";
const char freedom_info_line[]="Freedom - ARMADA_BOOT / " SELECTED_BLS;
const char freedom_profile_id[]="v1/ARMADA_BOOT/ext4/" SELECTED_BLS;
#ifdef FABL_NATIVE_DISK
char freedom_native_report[60]="none";
#else
char freedom_file_stats[60]="none";
// Only the fingerprint of the in-memory tree is exposed on a return to the
// paired host. It says nothing about kernel execution or update confirmation.
char freedom_disk_context[60]="none";
static UINT8 disk_tree_digest[32];
static const OABL_BUFFER *sealed_tree;
#endif
#define BLOCK_SIZE 4096u
#define BATCH_BLOCKS 256u

static BOOLEAN disk_ok(EFI_BLOCK_IO_PROTOCOL *io) {
    if (!io || !io->Media || !io->ReadBlocks || io->Media->BlockSize!=BLOCK_SIZE ||
        !io->Media->LogicalPartition || !io->Media->MediaPresent ||
        io->Media->RemovableMedia) return FALSE;
    UINTN align=io->Media->IoAlign;
    return align<=BLOCK_SIZE && (!align || !(align & (align-1)));
}

static BOOLEAN read_span(EFI_BLOCK_IO_PROTOCOL *io,UINT32 media,UINT8 *buf,Span s) {
    if (!s.count || s.block>io->Media->LastBlock ||
        s.count-1>io->Media->LastBlock-s.block) return FALSE;
    while (s.count) {
        UINTN n=s.count>BATCH_BLOCKS ? BATCH_BLOCKS : s.count;
        if (io->ReadBlocks(io,media,s.block,n*BLOCK_SIZE,buf)!=EFI_SUCCESS ||
            io->Media->MediaId!=media) return FALSE;
        s.block+=n;
        s.count-=n;
        buf+=n*BLOCK_SIZE;
    }
    return TRUE;
}

static BOOLEAN matching_volumes(EFI_BLOCK_IO_PROTOCOL *boot,EFI_BLOCK_IO_PROTOCOL *root) {
    if (!disk_ok(boot) || !disk_ok(root) ||
        boot->Media->LastBlock+1!=part_ARMADA_BOOT.blocks ||
        root->Media->LastBlock+1!=part_ARMADA_ROOT.blocks) return FALSE;
    EFI_PHYSICAL_ADDRESS page=0;
    if (gBS->AllocatePages(AllocateAnyPages,EfiLoaderData,1,&page)!=EFI_SUCCESS) return FALSE;
    UINT8 *p=(UINT8 *)(UINTN)page;
    BOOLEAN ok=read_span(boot,boot->Media->MediaId,p,(Span){0,1}) &&
        !CompareMem(p+1080,"\x53\xef",2) && !CompareMem(p+1128,boot_uuid,16) &&
        read_span(root,root->Media->MediaId,p,(Span){16,1}) &&
        !CompareMem(p+64,"_BHRfS_M",8) && !CompareMem(p+32,root_uuid,16);
    return gBS->FreePages(page,1)==EFI_SUCCESS && ok;
}

static void release(OABL_BUFFER *b) {
    if (b->Data) gBS->FreePages((EFI_PHYSICAL_ADDRESS)(UINTN)b->Data,b->Cap/BLOCK_SIZE);
    *b=(OABL_BUFFER){0};
}

static BOOLEAN get_file(EFI_BLOCK_IO_PROTOCOL *io,UINT32 media,const FileRef *ref,OABL_BUFFER *b) {
    if (ref->bytes==0 || ref->bytes>96*1024*1024) return FALSE;
    UINTN pages=EFI_SIZE_TO_PAGES(ref->bytes);
    EFI_PHYSICAL_ADDRESS addr=0;
    if (gBS->AllocatePages(AllocateAnyPages,EfiLoaderData,pages,&addr)!=EFI_SUCCESS) {
        trace("LINUX_ALLOC");
        return FALSE;
    }
    b->Data=(UINT8 *)(UINTN)addr;
    b->Cap=pages*BLOCK_SIZE;
    b->Len=ref->bytes;
    UINTN used=0;
    for (unsigned i=0;i<2;i++) {
        Span s=ref->spans[i];
        if (!s.count) break;
        if (s.count>pages-used || !read_span(io,media,b->Data+used*BLOCK_SIZE,s)) {
            trace("LINUX_READ");
            return FALSE;
        }
        used+=s.count;
    }
    if (used!=pages) return FALSE;
    UINT8 hash[32];
    Sha256(b->Data,b->Len,hash);
    if (CompareMem(hash,ref->sha256,sizeof hash)) {
        trace("LINUX_DIGEST");
        return FALSE;
    }
    return TRUE;
}

static BOOLEAN bound_file(EFI_BLOCK_IO_PROTOCOL *io,UINT32 media,const FileRef *ref) {
    OABL_BUFFER b={0};
    BOOLEAN ok=get_file(io,media,ref,&b);
    release(&b);
    return ok;
}

static BOOLEAN property_is(const VOID *tree,int n,const char *name,const VOID *bytes,int size) {
    int len;
    const VOID *value=fdt_getprop(tree,n,name,&len);
    return value && len==size && !CompareMem(value,bytes,size);
}

// This is a signed Freedom disk tree, not a Linux ESP trial or Android slot.
// Require the fixed BLS arguments to match it before binding a deployment.
static BOOLEAN disk_tree_ok(const OABL_BUFFER *src) {
    if (!src || !src->Data || src->Len!=file_board.bytes ||
        fdt_check_header(src->Data) || fdt_totalsize(src->Data)>src->Len ||
        fdt_node_check_compatible(src->Data,0,"lenovo,baldur")) return FALSE;
    const VOID *dt=src->Data;
    int n=fdt_path_offset(dt,"/chosen");
    static const char *const absent[]={
        "armada,boot-witness","armada,boot-source","armada,update-transaction",
        "armada,boot-recovery","armada,boot-recovery-version","armada,diagnostic-auto-return",
        "armada,fabl-selection","armada,fabl-trial","linux,initrd-start","linux,initrd-end"
    };
    if (n<0 || !property_is(dt,n,"armada,release-commit",expected_commit,sizeof expected_commit) ||
        !property_is(dt,n,"armada,root-medium","internal",sizeof "internal") ||
        !property_is(dt,n,"armada,boot-stage","os",sizeof "os") ||
        !property_is(dt,n,"bootargs",expected_board_args,sizeof expected_board_args) ||
        !property_is(dt,n,"kshim,initrd-entry","\0\0\0\5",4)) return FALSE;
    for (UINTN i=0;i<sizeof absent/sizeof *absent;i++) {
        int len;
        if (fdt_getprop(dt,n,absent[i],&len) || len!=-FDT_ERR_NOTFOUND) return FALSE;
    }
    return TRUE;
}

#ifndef FABL_NATIVE_DISK
// Prepare Freedom's data before requesting image loading. The ramdisk provider
// still owns the final buffer and its addresses. No firmware state changes here.
static EFI_STATUS prepare_disk_tree(const OABL_BUFFER *src,OABL_BUFFER *out) {
    if (!disk_tree_ok(src)) return EFI_COMPROMISED_DATA;
    UINTN cap=EFI_PAGES_TO_SIZE(EFI_SIZE_TO_PAGES(src->Len)+1);
    if (cap>1024*1024 || cap<=src->Len) return EFI_COMPROMISED_DATA;
    UINT8 *copy=AllocatePool(cap);
    if (!copy) return EFI_OUT_OF_RESOURCES;
    *out=(OABL_BUFFER){.Data=copy,.Len=cap,.Cap=cap};
    ZeroMem(copy,cap);
    CopyMem(copy,src->Data,src->Len);
    fdt_set_totalsize(copy,(UINT32)cap);
    int n=fdt_path_offset(copy,"/chosen");
    if (n<0 || fdt_delprop(copy,n,"kshim,initrd-entry") ||
        fdt_setprop(copy,n,"bootargs",disk_arguments,sizeof disk_arguments) ||
        fdt_setprop(copy,n,"armada,boot-source","armada_boot",sizeof "armada_boot") ||
        !property_is(copy,n,"bootargs",disk_arguments,sizeof disk_arguments) ||
        !property_is(copy,n,"armada,boot-source","armada_boot",sizeof "armada_boot"))
        return EFI_COMPROMISED_DATA;
    Sha256(copy,cap,disk_tree_digest);
    sealed_tree=out;
    static const char prefix[]="v1/" SELECTED_BLS "/";
    static const char hex[]="0123456789abcdef";
    UINTN k=sizeof prefix-1;
    CopyMem(freedom_disk_context,prefix,k);
    for (unsigned i=0;i<24;i++) {
        freedom_disk_context[k++]=hex[disk_tree_digest[i]>>4];
        freedom_disk_context[k++]=hex[disk_tree_digest[i]&15];
    }
    freedom_disk_context[k]=0;
    return EFI_SUCCESS;
}

// The approved image receives the same tree that was checked before loading.
EFI_STATUS selection_dtb(const OABL_BUFFER *src,const LinuxSelection *selection,
                         UINT8 *copy,UINTN cap) {
    if (selection || !src || src!=sealed_tree || !src->Data || !copy ||
        copy==src->Data || src->Len!=src->Cap || cap<src->Len || cap>1024*1024)
        return EFI_COMPROMISED_DATA;
    ZeroMem(copy,cap);
    CopyMem(copy,src->Data,src->Len);
    UINT8 checked[32];
    Sha256(copy,src->Len,checked);
    if (CompareMem(checked,disk_tree_digest,sizeof checked)) return EFI_COMPROMISED_DATA;
    return EFI_SUCCESS;
}

#endif

static BOOLEAN selected_entry(OABL_BUFFER *raw,BLS_TYPE1 *bls) {
    if (!BlsParseType1((OABL_TEXT){(const char *)raw->Data,raw->Len},bls)) return FALSE;
    return bls->Version && TextEqStr(TextOf(bls->Version),SELECTED_BLS) && bls->Kernel &&
        TextEqStr(TextOf(bls->Kernel),expected_kernel) && bls->Initrd.Count==1 &&
        TextEqStr(TextOf(bls->Initrd.Items[0]),expected_initrd) && bls->Options.Count==1 &&
        TextEqStr(TextOf(bls->Options.Items[0]),expected_options) && !bls->Devicetree &&
        !bls->DevicetreeOverlay.Count && !bls->Efi && !bls->Uki;
}

// Compare the entire reserved-memory subtree even if the /memory update moved it.
static const VOID *reserved_bytes(const VOID *dt,int *length) {
    int start=fdt_path_offset(dt,"/reserved-memory"),depth=0,end=start;
    if (start<0) return NULL;
    do {
        UINT32 tag=fdt_next_tag(dt,end,&end);
        if (end<0 || tag==FDT_END) return NULL;
        if (tag==FDT_BEGIN_NODE) depth++;
        if (tag==FDT_END_NODE) depth--;
    } while (depth>0);
    if (depth || end<=start) return NULL;
    *length=end-start;
    return fdt_offset_ptr(dt,start,*length);
}

extern char fabl_native_range(const VOID *,UINTN,UINT64,UINT64,UINT64,UINT64,UINT64,UINT64 *);
extern char fabl_native_initrd(VOID *,UINTN,UINT64,UINT64,UINT64,UINT64);
char arm64_window_result='-';
char arm64_classic='-',arm64_layout='-',arm64_pages='-';
UINT16 arm64_low_mib,arm64_high_mib;

typedef struct {UINT64 start,bytes;} DiskArea;
typedef struct {
    VOID *tree;
    UINTN cap;
    EFI_MEMORY_DESCRIPTOR *map;
    UINTN count;
} DiskMap;

static char place(const DiskMap *view,DiskArea *wanted,const DiskArea *skip,BOOLEAN strict) {
    const UINT64 limit=1ULL<<32;
    char result='N';
    for (UINTN i=0;i<view->count;i++) {
        EFI_MEMORY_DESCRIPTOR e=view->map[i];
        UINT64 lo=e.PhysicalStart,hi=lo+(e.NumberOfPages<<12);
        if (lo>=limit || e.Type!=EfiConventionalMemory || (e.Attribute&EFI_MEMORY_RUNTIME)) continue;
        // Reproduce the original conservative filter separately from the firmware test.
        if (strict && (!(e.Attribute&EFI_MEMORY_WB) ||
            (e.Attribute&(EFI_MEMORY_RP|EFI_MEMORY_WP|EFI_MEMORY_RO)))) continue;
        char r=fabl_native_range(view->tree,view->cap,lo,hi>limit?limit:hi,wanted->bytes,
                                skip?skip->start:0,skip?skip->bytes:0,&wanted->start);
        if (r=='N') continue;
        result=r;
        if (r!='X') break;
    }
    return result;
}

typedef struct {
    UINT64 cells[2*64];
    int len;
} RamReg;

// The reader holds empty data pages until both authenticators have returned.
typedef struct {
    DiskArea area[2];
    UINTN count;
    BOOLEAN kernel_code;
    RamReg initial;
    UINTN ram_ranges,final_ranges;
    UINT64 ram_bytes,final_bytes;
} DiskHold;

static BOOLEAN release_pages(DiskHold *hold) {
    BOOLEAN ok=TRUE;
    while (hold->count) {
        DiskArea a=hold->area[--hold->count];
        if (gBS->FreePages(a.start,a.bytes>>12)!=EFI_SUCCESS) ok=FALSE;
    }
    return ok;
}

static char try_pages(const DiskArea area[2],UINTN count,DiskHold *keep) {
    if (!gBS->AllocatePages || !gBS->FreePages || !count || count>2 || (keep && keep->count)) return 'U';
    DiskHold local={0};
    char result='P';
    for (UINTN i=0;i<count;i++) {
        EFI_PHYSICAL_ADDRESS addr=area[i].start;
        if (gBS->AllocatePages(AllocateAddress,EfiLoaderData,area[i].bytes>>12,
                               &addr)!=EFI_SUCCESS) {result='D';break;}
        local.area[local.count++]=(DiskArea){addr,area[i].bytes};
        if (addr!=area[i].start) {result='D';break;}
    }
    if (result=='P' && keep) *keep=local;
    else if (!release_pages(&local)) return 'F';
    return result;
}

static char fit_data(const DiskMap *view,DiskArea area[2]) {
    // kShimC rounds both the ramdisk and its exclusion to a 64 KiB page.
    UINT64 image=(native_image_bytes+65535)&~65535ULL;
    UINT64 tail=(((UINT64)file_ramdisk.bytes+65535)&~65535ULL)+(256*1024);
    area[0]=(DiskArea){0,image+tail};
    area[1]=(DiskArea){0,tail};
    char rc=place(view,&area[0],NULL,FALSE);
    if (rc=='M') return 'M';
    UINTN count=1;
    UINT64 start=area[0].start+image;
    if (rc!='P') {
        count=2;
        area[0].bytes=image;
        rc=place(view,&area[0],NULL,FALSE);
        if (rc!='P') return rc=='M'?'M':'K';
        rc=place(view,&area[1],&area[0],FALSE);
        if (rc!='P') return rc=='M'?'M':'R';
        start=area[1].start;
    }
    if (fabl_native_initrd(view->tree,view->cap,area[0].start,native_image_bytes,
                            start,file_ramdisk.bytes)!='P') return 'I';
    return count==1?'C':'S';
}

static void max_mib(UINT16 *field,UINT64 bytes) {
    UINT64 mib=bytes>>20;
    if (mib>*field) *field=mib>65535?65535:(UINT16)mib;
}

#ifdef FABL_NATIVE_DISK
static DiskCoverage coverage;
static BOOLEAN compare_reserved(const VOID *tree,UINTN cap,const EFI_MEMORY_DESCRIPTOR *map,
                                UINTN count,const RamPartitionEntry *banks,UINT32 n) {
    if (fabl_disk_coverage(tree,cap,&coverage)) return FALSE;
    for (UINTN i=0;i<count;i++) {
        const EFI_MEMORY_DESCRIPTOR *p=map+i;
        BOOLEAN runtime=(p->Attribute&EFI_MEMORY_RUNTIME)!=0 ||
            p->Type==EfiRuntimeServicesData || p->Type==EfiRuntimeServicesCode;
        if (!runtime && p->Type!=EfiReservedMemoryType && p->Type!=EfiUnusableMemory &&
            p->Type!=EfiACPIMemoryNVS) continue;
        UINT64 lo=p->PhysicalStart,hi=lo+(p->NumberOfPages<<12);
        for (UINT32 j=0;j<n;j++) {
            UINT64 start=banks[j].Base,end=start+banks[j].AvailableLength;
            if (hi>start && end>lo)
                fabl_disk_compare(&coverage,lo>start?lo:start,hi<end?hi:end,runtime);
        }
    }
    return coverage.examined<(1ULL<<36);
}

static BOOLEAN add_ram(RamReg *ram,UINT64 lo,UINT64 hi) {
    if (lo>~(UINT64)0-4095) return TRUE;
    lo=(lo+4095)&~4095ULL;
    hi&=~4095ULL;
    if (hi<=lo) return TRUE;
    int i=ram->len/sizeof(UINT64);
    if (i) {
        UINT64 base=fdt64_to_cpu(ram->cells[i-2]);
        UINT64 end=base+fdt64_to_cpu(ram->cells[i-1]);
        if (lo<end) return FALSE;
        if (lo==end) {
            ram->cells[i-1]=cpu_to_fdt64(hi-base);
            return TRUE;
        }
    }
    if (ram->len>=(int)sizeof ram->cells) return FALSE;
    ram->cells[i]=cpu_to_fdt64(lo);
    ram->cells[i+1]=cpu_to_fdt64(hi-lo);
    ram->len+=16;
    return TRUE;
}

// Lower bound for this snapshot only. An absent descriptor is never proof
// of usable RAM. Keep the signed board's reserved-memory subtree intact.
static BOOLEAN project_ram(const DiskMap *view,const RamPartitionEntry *banks,
                           UINT32 count,RamReg *ram) {
    ram->len=0;
    for (UINTN i=0;i<view->count;i++) {
        const EFI_MEMORY_DESCRIPTOR *p=view->map+i;
        if (p->Type!=EfiConventionalMemory || (p->Attribute&(EFI_MEMORY_RUNTIME|EFI_MEMORY_SP)))
            continue;
        UINT64 start=p->PhysicalStart,end=start+(p->NumberOfPages<<12);
        for (UINT32 j=0;j<count;j++) {
            UINT64 lo=banks[j].Base,hi=lo+banks[j].AvailableLength;
            if (lo>=end) break;
            if (hi<=start) continue;
            if (lo<start) lo=start;
            if (hi>end) hi=end;
            for (UINTN k=0;k<coverage.count && lo<hi;k++) {
                MemorySpan r=coverage.fixed[k];
                if (r.hi<=lo) continue;
                if (r.lo>=hi) break;
                if (lo<r.lo && !add_ram(ram,lo,r.lo)) return FALSE;
                lo=r.hi;
            }
            if (lo<hi && !add_ram(ram,lo,hi)) return FALSE;
        }
    }
    int mem=fdt_path_offset(view->tree,"/memory");
    int len=0;
    if (!ram->len || mem<0 || fdt_getprop(view->tree,mem,"linux,usable-memory",&len) ||
        len!=-FDT_ERR_NOTFOUND) return FALSE;
    return !fdt_setprop(view->tree,mem,"reg",ram->cells,ram->len) &&
        property_is(view->tree,mem,"reg",ram->cells,ram->len);
}
#endif

enum { MAP_BYTES=256*1024 };
static UINTN read_map_key(UINT8 *map,UINTN *map_key) {
    const UINTN limit=MAP_BYTES;
    UINTN size=limit,key=0,stride=0;
    UINT32 version=0;
    if (!gBS || !gBS->GetMemoryMap ||
        gBS->GetMemoryMap(&size,(EFI_MEMORY_DESCRIPTOR *)map,&key,&stride,&version)!=EFI_SUCCESS ||
        version!=EFI_MEMORY_DESCRIPTOR_VERSION || stride<sizeof(EFI_MEMORY_DESCRIPTOR) ||
        !size || size>limit || size%stride) return 0;
    // Firmware stride may include padding and the descriptors need not be ordered.
    EFI_MEMORY_DESCRIPTOR *list=(EFI_MEMORY_DESCRIPTOR *)map;
    UINTN n=size/stride;
    for (UINTN i=0;i<n;i++) {
        EFI_MEMORY_DESCRIPTOR current;
        CopyMem(&current,map+i*stride,sizeof current);
        UINTN j=i;
        while (j && list[j-1].PhysicalStart>current.PhysicalStart) {
            list[j]=list[j-1];
            j--;
        }
        list[j]=current;
    }
    // Validate all intervals before accepting a candidate, even later runtime entries.
    UINT64 previous=0;
    for (UINTN i=0;i<n;i++) {
        EFI_MEMORY_DESCRIPTOR region=list[i];
        UINT64 lo=region.PhysicalStart,pages=region.NumberOfPages;
        if (!pages || lo<previous || (lo&4095) || pages>((~(UINT64)0-lo)>>12)) return 0;
        previous=lo+(pages<<12);
    }
    if (map_key) *map_key=key;
    return n;
}

static UINTN read_map(UINT8 *map) {
    return read_map_key(map,NULL);
}

static char check_window(VOID *tree,UINTN cap,DiskArea area[2],
                         const RamPartitionEntry *banks,UINT32 bank_count,RamReg *ram) {
    const UINT64 ceiling=1ULL<<32;
    arm64_classic=arm64_layout='M';
    if (!gBS || !gBS->GetMemoryMap) return 'M';
    UINT8 *map=AllocatePool(MAP_BYTES);
    if (!map) return 'M';
    char result='M';
    UINTN n=read_map(map);
    if (!n) goto done;
    EFI_MEMORY_DESCRIPTOR *list=(EFI_MEMORY_DESCRIPTOR *)map;
    // Attribute is a capability mask. Only AllocatePages decides whether
    // the firmware will actually grant the requested range as loader data.
    for (UINTN i=0;i<n;i++) {
        EFI_MEMORY_DESCRIPTOR region=list[i];
        UINT64 lo=region.PhysicalStart,pages=region.NumberOfPages;
        if (region.Type!=EfiConventionalMemory || (region.Attribute&EFI_MEMORY_RUNTIME)) continue;
        UINT64 hi=lo+(pages<<12);
        if (lo<ceiling) max_mib(&arm64_low_mib,(hi<ceiling?hi:ceiling)-lo);
        if (hi>ceiling) max_mib(&arm64_high_mib,hi-(lo>ceiling?lo:ceiling));
    }
    DiskMap view={tree,cap,list,n};
#ifdef FABL_NATIVE_DISK
    if (!compare_reserved(tree,cap,list,n,banks,bank_count)) goto done;
    if (ram && !project_ram(&view,banks,bank_count,ram)) {
        arm64_layout='I';
        goto done;
    }
#else
    (void)banks;(void)bank_count;(void)ram;
#endif
    DiskArea original={0,270794752};
    result=place(&view,&original,NULL,TRUE);
    arm64_classic=place(&view,&original,NULL,FALSE);
    arm64_layout=fit_data(&view,area);
done:
    FreePool(map);
    return result;
}

// Exercise the signed board tree in scratch RAM only. This does not add
// firmware reservations, publish a table, or make any boot decision.
static char check_ram_tree(const OABL_BUFFER *src,const RamPartitionEntry *banks,
                           UINT32 n,UINT32 *reserved,DiskHold *keep) {
    if (!n || n>64 || !banks || !disk_tree_ok(src)) return 'I';
    const VOID *dt=src->Data;
    const UINT32 two=cpu_to_fdt32(2);
    int memory=fdt_path_offset(dt,"/memory"),len=0;
    const UINT8 *reg=memory>=0 ? fdt_getprop(dt,memory,"reg",&len) : NULL;
    if (!property_is(dt,0,"#address-cells",&two,4) || !property_is(dt,0,"#size-cells",&two,4) ||
        !reg || len!=16 || !property_is(dt,memory,"device_type","memory",7)) return 'I';
    for (int i=8;i<16;i++) if (reg[i]) return 'I';
    int node,oldlen=0,newlen=0;
    const VOID *old=reserved_bytes(dt,&oldlen);
    if (!old) return 'I';
    int parent=fdt_path_offset(dt,"/reserved-memory");
    UINT32 count=0;
    fdt_for_each_subnode(node,dt,parent) count++;
    if (!count || count>255 || node!=-FDT_ERR_NOTFOUND) return 'I';
    RamReg ram={.len=(int)n*16};
    UINT64 end=0;
    for (UINT32 i=0;i<n;i++) {
        UINT64 base=banks[i].Base,size=banks[i].AvailableLength;
        if (!size || base<end || base>~(UINT64)0-size) return 'I';
        ram.cells[2*i]=cpu_to_fdt64(base);
        ram.cells[2*i+1]=cpu_to_fdt64(size);
        end=base+size;
    }
    UINTN cap=src->Len+4096;
    VOID *copy=AllocatePool(cap);
    if (!copy) return 'F';
    char state='F';
    ZeroMem(copy,cap);
    CopyMem(copy,dt,src->Len);
    fdt_set_totalsize(copy,(UINT32)cap);
    if (!fdt_setprop(copy,memory,"reg",ram.cells,ram.len) && !fdt_check_header(copy) &&
        property_is(copy,fdt_path_offset(copy,"/memory"),"reg",ram.cells,ram.len) &&
        property_is(copy,fdt_path_offset(copy,"/chosen"),"bootargs",expected_board_args,
                    sizeof expected_board_args)) {
        const VOID *new_bytes=reserved_bytes(copy,&newlen);
        if (new_bytes && oldlen==newlen && !CompareMem(old,new_bytes,oldlen)) {
            *reserved=count;
            state='T';
            DiskArea area[2]={0};
            arm64_window_result=check_window(copy,cap,area,banks,n,keep?&ram:NULL);
            new_bytes=reserved_bytes(copy,&newlen);
            if (!new_bytes || newlen!=oldlen || CompareMem(old,new_bytes,oldlen) ||
                !property_is(copy,fdt_path_offset(copy,"/memory"),"reg",ram.cells,ram.len) ||
                !property_is(copy,fdt_path_offset(copy,"/chosen"),"bootargs",expected_board_args,
                             sizeof expected_board_args)) arm64_layout='I';
            if (arm64_layout=='C' || arm64_layout=='S')
                arm64_pages=try_pages(area,arm64_layout=='C'?1:2,keep);
#ifdef FABL_NATIVE_DISK
            if (arm64_pages=='P') {
                int chosen=fdt_path_offset(copy,"/chosen");
                if (chosen<0 || fdt_setprop(copy,chosen,"bootargs",disk_arguments,sizeof disk_arguments) ||
                    fdt_setprop(copy,chosen,"armada,boot-source","armada_boot",sizeof "armada_boot") ||
                    !property_is(copy,chosen,"bootargs",disk_arguments,sizeof disk_arguments) ||
                    !property_is(copy,chosen,"armada,boot-source","armada_boot",sizeof "armada_boot") ||
                    !property_is(copy,fdt_path_offset(copy,"/memory"),"reg",ram.cells,ram.len) ||
                    !(new_bytes=reserved_bytes(copy,&newlen)) || newlen!=oldlen ||
                    CompareMem(old,new_bytes,oldlen)) arm64_layout='I';
                else if (keep) {
                    keep->initial=ram;
                    keep->ram_ranges=ram.len/16;
                    for (UINTN i=0;i<keep->ram_ranges;i++)
                        keep->ram_bytes+=fdt64_to_cpu(ram.cells[2*i+1]);
                }
            }
#endif
        }
    }
    FreePool(copy);
    return state;
}

char arm64_disk_tree(const RamPartitionEntry *banks,UINT32 n,UINT32 *reserved) {
    arm64_window_result='-';
    arm64_classic=arm64_layout=arm64_pages='-';
    arm64_low_mib=arm64_high_mib=0;
    *reserved=0;
    EFI_HANDLE bh=metadata_volume(&part_ARMADA_BOOT,NULL);
    EFI_HANDLE rh=metadata_volume(&part_ARMADA_ROOT,NULL);
    if (!bh || !rh || !same_disk(bh,rh) || !on_provisioned_disk(bh,&anchor_part)) return 'D';
    EFI_BLOCK_IO_PROTOCOL *disk=GetProtocol(bh,&gEfiBlockIoProtocolGuid);
    EFI_BLOCK_IO_PROTOCOL *root=GetProtocol(rh,&gEfiBlockIoProtocolGuid);
    if (!matching_volumes(disk,root)) return 'D';
    UINT32 id=disk->Media->MediaId;
    OABL_BUFFER entry={0},dt={0};
    BLS_TYPE1 bls={0};
    char state='S';
    if (get_file(disk,id,&file_bls,&entry) && selected_entry(&entry,&bls) &&
        bound_file(disk,id,&file_manifest) && bound_file(disk,id,&file_signature) &&
        bound_file(disk,id,&file_binding) &&
#ifdef FABL_CURRENT_13
        bound_file(disk,id,&file_pending) && bound_file(disk,id,&file_finished) &&
#endif
        get_file(disk,id,&file_board,&dt) && disk->Media->MediaId==id && disk->Media->MediaPresent)
        state=check_ram_tree(&dt,banks,n,reserved,NULL);
    BlsType1Free(&bls);
    release(&dt);
    release(&entry);
    return state;
}

// The existence of Block IO alone says nothing about UEFI filesystem support.
char freedom_boot_fs(void) {
    EFI_HANDLE bh=metadata_volume(&part_ARMADA_BOOT,NULL);
    if (!bh || !on_provisioned_disk(bh,&anchor_part)) return '?';
    return GetProtocol(bh,&gEfiSimpleFileSystemProtocolGuid) ? '1' : '0';
}

#ifdef FABL_NATIVE_DISK
#include "signed_read.h"
#else
// Use the EFI filesystem driver contained in the signed menu only if the
// selected boot handle lacks SimpleFS. Never replace a firmware filesystem.
static EFI_STATUS mount_boot(EFI_HANDLE h,EFI_HANDLE *owned) {
    if (GetProtocol(h,&gEfiSimpleFileSystemProtocolGuid)) return EFI_SUCCESS;
    EFI_HANDLE drv=NULL;
    EFI_STATUS rc=gBS->LoadImage(FALSE,gImageHandle,NULL,(VOID *)fs_pe,sizeof fs_pe,&drv);
    if (rc!=EFI_SUCCESS || !drv) {
        if (drv) gBS->UnloadImage(drv);
        trace("EXT4_DRIVER_LOAD");
        return rc==EFI_SUCCESS ? EFI_PROTOCOL_ERROR : rc;
    }
    EFI_LOADED_IMAGE_PROTOCOL *li=GetProtocol(drv,&gEfiLoadedImageProtocolGuid);
    if (!li || li->ParentHandle!=gImageHandle || li->SystemTable!=gST ||
        li->ImageCodeType!=EfiBootServicesCode || li->LoadOptions || li->LoadOptionsSize) {
        gBS->UnloadImage(drv);
        trace("EXT4_DRIVER_TYPE");
        return EFI_PROTOCOL_ERROR;
    }
    rc=StartImageFreeExitData(drv);
    if (rc!=EFI_SUCCESS) {trace("EXT4_MOUNT");return rc;}
    *owned=drv;
    if (!GetProtocol(h,&gEfiSimpleFileSystemProtocolGuid)) {
        trace("EXT4_INTERFACE");
        return EFI_NOT_FOUND;
    }
    return EFI_SUCCESS;
}

static EFI_STATUS boot_file(EFI_HANDLE h,const char *path,const FileRef *pin,OABL_BUFFER *out) {
    EFI_STATUS rc=read_file(h,path,pin->bytes,out);
    if (rc!=EFI_SUCCESS) return rc;
    UINT8 digest[32];
    Sha256(out->Data,out->Len,digest);
    if (out->Len!=pin->bytes || CompareMem(digest,pin->sha256,32)) return EFI_CRC_ERROR;
    return EFI_SUCCESS;
}

static EFI_STATUS verify_active_file(EFI_HANDLE h,const char *path,const FileRef *pin) {
    OABL_BUFFER tmp={0};
    EFI_STATUS rc=boot_file(h,path,pin,&tmp);
    BufferFree(&tmp);
    return rc;
}

EFI_STATUS start_measured_freedom(void) {
    sealed_tree=NULL;
    CopyMem(freedom_disk_context,"none",sizeof "none");
    EFI_HANDLE bh=metadata_volume(&part_ARMADA_BOOT,NULL);
    EFI_HANDLE rh=metadata_volume(&part_ARMADA_ROOT,NULL);
    if (!bh || !rh || !same_disk(bh,rh) || !on_provisioned_disk(bh,&anchor_part)) {
        trace("LINUX_VOLUME");
        return EFI_NOT_FOUND;
    }
    EFI_BLOCK_IO_PROTOCOL *disk=GetProtocol(bh,&gEfiBlockIoProtocolGuid);
    EFI_BLOCK_IO_PROTOCOL *root=GetProtocol(rh,&gEfiBlockIoProtocolGuid);
    if (!matching_volumes(disk,root)) {
        trace("LINUX_UUID");
        return EFI_NO_MEDIA;
    }
    UINT32 id=disk->Media->MediaId;
    EFI_STATUS rc=EFI_SECURITY_VIOLATION;
    OABL_BUFFER entry={0},kernel={0},rd={0},dt={0},checked={0},tree={0};
    EFI_HANDLE fs_driver=NULL;
    BLS_TYPE1 bls={0};
    char *kernel_path=NULL;
    if (!get_file(disk,id,&file_bls,&entry) || !selected_entry(&entry,&bls)) {
        trace("LINUX_BLS");
        goto out;
    }
    if (!bound_file(disk,id,&file_manifest) || !bound_file(disk,id,&file_signature) ||
        !bound_file(disk,id,&file_binding)) {
        trace("LINUX_BINDING");
        goto out;
    }
    trace("LINUX_BLS" SELECTED_BLS "_OK");
#ifndef FABL_CURRENT_13
    if (!get_file(disk,id,&file_ramdisk,&rd)) {trace("LINUX_RAMDISK");goto out;}
#endif
    if (!get_file(disk,id,&file_board,&dt)) {trace("LINUX_BOARD");goto out;}
    // Type #1 paths are relative to the file system holding the entry.
    // This volume provides /boot -> . for the paths in the pinned BLS.
    kernel_path=BootEntryUefiPath(TextOf(bls.Kernel));
    if (!kernel_path || kernel_path[0]!='\\') goto out;
    rc=mount_boot(bh,&fs_driver);
    if (rc!=EFI_SUCCESS) goto out;
    trace("EXT4_READY");
    rc=boot_file(bh,"\\loader\\entries\\ostree-" SELECTED_BLS ".conf",&file_bls,&checked);
    if (rc!=EFI_SUCCESS) {trace("EXT4_BLS");goto out;}
    // Disk source is only valid while the selected directory still points to
    // the same measured binding, manifest, signature and board.
    rc=verify_active_file(bh,DISK_DIR "binding.bin",&file_binding);
    if (rc==EFI_SUCCESS)
        rc=verify_active_file(bh,DISK_DIR "TB323FU\\manifest.bin",&file_manifest);
    if (rc==EFI_SUCCESS)
        rc=verify_active_file(bh,DISK_DIR "TB323FU\\manifest.sig",&file_signature);
    if (rc==EFI_SUCCESS)
        rc=verify_active_file(bh,DISK_DIR "TB323FU\\board.dtb",&file_board);
    if (rc!=EFI_SUCCESS) {trace("LINUX_DISK_SOURCE");goto out;}
#ifdef FABL_CURRENT_13
    // Never consume, repair or synthesize a legacy update receipt here.
    rc=verify_active_file(bh,"\\armada\\pending-switch.json",&file_pending);
    if (rc==EFI_SUCCESS)
        rc=verify_active_file(bh,"\\armada\\finished-switch.json",&file_finished);
    if (rc!=EFI_SUCCESS) {trace("LINUX_SWITCH");goto out;}
    char *rd_path=BootEntryUefiPath(TextOf(bls.Initrd.Items[0]));
    if (!rd_path) {rc=EFI_OUT_OF_RESOURCES;goto out;}
    rc=boot_file(bh,rd_path,&file_ramdisk,&rd);
    FreePool(rd_path);
    if (rc!=EFI_SUCCESS) {trace("LINUX_RAMDISK");goto out;}
    trace("LEGACY_MATCH");
#endif
    rc=boot_file(bh,kernel_path,&file_kernel,&kernel);
    if (rc!=EFI_SUCCESS) {trace("EXT4_KERNEL");goto out;}
    if (disk->Media->MediaId!=id || !disk->Media->MediaPresent) {
        rc=EFI_MEDIA_CHANGED;
        trace("EXT4_MEDIA");
        goto out;
    }
    trace("LINUX_FILES_OK");
    rc=prepare_disk_tree(&dt,&tree);
    if (rc!=EFI_SUCCESS) {trace("LINUX_CONTEXT");goto out;}
    trace("LINUX_CONTEXT_READY");
    int previous=exec_count(exec_table());
#ifdef FABL_TB323FU_FILE13
    EFI_HANDLE child=NULL;
    EFI_GUID stats_guid=FABL_LOAD_STATS_GUID;
    LoadStats stats={.state='o'};
    LoadObserver *observer=fs_driver ? GetProtocol(fs_driver,&stats_guid) : NULL;
    rc=boot_checked_path(bh,disk,id,kernel_path,&kernel,&child,observer,&stats);
    describe_load(&stats,freedom_file_stats);
    if (rc==EFI_SUCCESS) {
        rc=prepare_loaded_kernel(bh,child,disk_arguments,&rd,&tree,NULL);
        child=NULL; // prepare_loaded_kernel consumes the handle on every path.
    }
#else
    rc=prepare_kernel(bh,kernel_path,disk_arguments,&kernel,&rd,&tree,NULL);
#endif
    if ((rc==EFI_ACCESS_DENIED || rc==EFI_SECURITY_VIOLATION) && linux_loader_returned())
        exec_report(previous,bh,kernel_path);
out:
    sealed_tree=NULL;
    BufferFree(&tree);
    BufferFree(&checked);
    if (fs_driver && gBS->UnloadImage(fs_driver)!=EFI_SUCCESS) trace("EXT4_DETACH");
    FreePool(kernel_path);
    BlsType1Free(&bls);
    release(&dt);
#ifdef FABL_CURRENT_13
    BufferFree(&rd);
#else
    release(&rd);
#endif
    BufferFree(&kernel);
    release(&entry);
    return rc;
}
#endif
