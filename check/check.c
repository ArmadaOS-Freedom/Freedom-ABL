// SPDX-License-Identifier: GPL-3.0-or-later
// Host-only UEFI doubles. No image is mapped executable or invoked.
#include "firmware.h"
#include "bindings.h"
#include "Core/BootEntry.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {UINT32 block,count;} Span;
typedef struct {UINT32 bytes;UINT8 sha256[32];Span spans[2];} FileRef;
#include "freedom_profile.h"
#include <Protocol/EFIRamPartition.h>
char arm64_disk_tree(const RamPartitionEntry *,UINT32,UINT32 *);
extern char arm64_window_result;
extern char arm64_classic,arm64_layout,arm64_pages;
extern UINT16 arm64_low_mib,arm64_high_mib;
static UINT64 live[2];
static UINTN extent[2],held,claimed;
static int map_case;
static EFI_BLOCK_IO_MEDIA rootmedia;
#ifdef CHECK_TRANSFER
#include <Protocol/DeferredImageLoad.h>
static UINT8 *backing[2];
static int codes,enters,exits,resets;
static UINT8 *ramdisk_copy,*checked_kernel;
static _Alignas(4096) UINT8 queued[4096];
static EFI_DEFERRED_IMAGE_LOAD_PROTOCOL queue;
static EFI_GUID queue_guid=EFI_DEFERRED_IMAGE_LOAD_PROTOCOL_GUID;
#endif
#ifdef CHECK_NATIVE_DISK
static int bulk_pages,inspected,final_maps;
static unsigned auth_calls;
#endif
static EFI_STATUS EFIAPI memory_map(UINTN *bytes,EFI_MEMORY_DESCRIPTOR *map,UINTN *key,
                                  UINTN *stride,UINT32 *version) {
    *key=1;
    *stride=sizeof *map;
    *version=EFI_MEMORY_DESCRIPTOR_VERSION;
    if (!map || *bytes<sizeof *map) {*bytes=sizeof *map;return EFI_BUFFER_TOO_SMALL;}
    *bytes=sizeof *map;
    *map=(EFI_MEMORY_DESCRIPTOR){.Type=EfiConventionalMemory,.PhysicalStart=0x80000000,
                                  .NumberOfPages=0x80000,.Attribute=EFI_MEMORY_WB};
#ifdef CHECK_TRANSFER
    if (map_case==32 && auth_calls) {
        *map=(EFI_MEMORY_DESCRIPTOR){.Type=EfiBootServicesData,.PhysicalStart=(UINTN)queued,
                                     .NumberOfPages=1,.Attribute=EFI_MEMORY_WB};
        return EFI_SUCCESS;
    }
#endif
#ifdef CHECK_NATIVE_DISK
    if (held && bulk_pages) {
        final_maps++;
#ifdef CHECK_TRANSFER
        if (map_case==40 && final_maps==1) {if (!ramdisk_copy) abort();ramdisk_copy[17]^=1;}
        if (map_case==45 && final_maps==1) rootmedia.MediaId++;
#endif
        if (map_case==26 || (map_case==52 && final_maps==2)) return EFI_DEVICE_ERROR;
        // Firmware may coalesce a neighbour's loader allocation with ours.
        UINTN n=0;
        for (UINTN i=held;i--;) {
            map[n++]=(EFI_MEMORY_DESCRIPTOR){.Type=EfiLoaderData,.PhysicalStart=live[i],
                                             .NumberOfPages=extent[i]+1,.Attribute=EFI_MEMORY_WB};
#ifdef CHECK_TRANSFER
            if (backing[i]) {
                map[n-1].NumberOfPages=extent[i];
                if (!i) map[n-1].Type=EfiLoaderCode;
                if (!i && map_case==38) map[n-1].Attribute|=EFI_MEMORY_XP;
                if (i && map_case==39 && final_maps>=3) map[n-1].NumberOfPages--;
                if (i && map_case==43 && final_maps==4) map[n-1].Type=EfiRuntimeServicesData;
                if (final_maps==2) {
                    if (!i && map_case==46) map[n-1].Type=EfiLoaderData;
                    if (!i && map_case==47) map[n-1].Attribute&=~EFI_MEMORY_WB;
                    if (map_case==48) map[n-1].Attribute|=EFI_MEMORY_WP;
                    if (!i && map_case==49) map[n-1].Attribute|=EFI_MEMORY_RO;
                    if (!i && map_case==50) map[n-1].Attribute|=EFI_MEMORY_RP;
                    if (i && map_case==51) map[n-1].Type=EfiLoaderCode;
                    if (i && map_case==53) map[n-1].NumberOfPages--;
                }
            }
            *key=100+final_maps;
#endif
        }
        if (map_case==27) map->Type=EfiConventionalMemory;
        if (map_case==28) map->Attribute|=EFI_MEMORY_RUNTIME;
        if (map_case==29) map->NumberOfPages-=2;
        if (map_case==30) {map[n]=map[0];n++;}
        if (map_case==31) map->Attribute|=EFI_MEMORY_SP;
        // The first snapshot only reported this page in case 24.
        map[n++]=(EFI_MEMORY_DESCRIPTOR){.Type=EfiConventionalMemory,
                                         .PhysicalStart=0x200001000ULL,.NumberOfPages=1};
        map[n++]=(EFI_MEMORY_DESCRIPTOR){.Type=EfiRuntimeServicesData,
                                         .PhysicalStart=0x200005000ULL,.NumberOfPages=1};
        *bytes=n*sizeof *map;
        return EFI_SUCCESS;
    }
    if (map_case==22 || map_case==23) {
        map->PhysicalStart=0xD8000000ULL;
        map->NumberOfPages=(bulk_pages || map_case==23?36:128)*256;
    }
    if (map_case==24) {
        // Shuffled, adjacent, runtime, allocated, unreported and outside RAM.
        *bytes=8*sizeof *map;
        map->PhysicalStart=0xD8000000ULL;
        map->NumberOfPages=128*256;
        for (int i=1;i<=6;i++) {
            map[i]=*map;
            map[i].PhysicalStart=0x200000000ULL+4096*(6-i);
            map[i].NumberOfPages=1;
        }
        map[1].PhysicalStart=0x480000000ULL;
        map[2].PhysicalStart+=4096;
        map[3].Type=EfiLoaderData;
        map[4].Attribute|=EFI_MEMORY_RUNTIME;
        map[7]=*map;
        map[7].PhysicalStart=0x300000000ULL;
        map[7].Attribute|=EFI_MEMORY_SP;
    }
    if (map_case==25) {
        *bytes=65*sizeof *map;
        map->PhysicalStart=0xD8000000ULL;
        map->NumberOfPages=128*256;
        for (int i=1;i<=64;i++) {
            map[i]=*map;
            map[i].PhysicalStart=0x200000000ULL+8192*i;
            map[i].NumberOfPages=1;
        }
    }
#endif
    if (map_case==21) {
        *bytes=4*sizeof *map;
        map[1]=map[2]=map[3]=map[0];
        map[1].Type=EfiRuntimeServicesData;map[1].PhysicalStart=0x320000000ULL;
        map[1].NumberOfPages=2;
        map[2].Type=EfiReservedMemoryType;map[2].PhysicalStart=0x330000000ULL;
        map[2].NumberOfPages=1;
        map[3].Type=EfiReservedMemoryType;map[3].PhysicalStart=0;
        map[3].NumberOfPages=2;
    }
    if (map_case==1) map->NumberOfPages=0x1000;
    if (map_case==2) map->Type=EfiRuntimeServicesData;
    if (map_case==3) map->PhysicalStart=0x100000000ULL;
    if (map_case==4) map->NumberOfPages=~0ULL;
    if (map_case==5) *stride=0;
    if (map_case==6) return EFI_DEVICE_ERROR;
    if (map_case==7) map->Attribute|=EFI_MEMORY_RO;
    if (map_case==8) map->PhysicalStart=0;
    if (map_case==9) (*version)++;
    if (map_case>=10 && map_case<=13) {
        *bytes=2*sizeof *map;
        map[1]=map[0];
        map[1].Type=EfiRuntimeServicesData;
        if (map_case==11) map[1].PhysicalStart=0x100000000ULL;
        if (map_case==12) map[1].NumberOfPages=0;
        if (map_case==13) {
            EFI_MEMORY_DESCRIPTOR lower=map[1];
            lower.PhysicalStart=0;
            *stride=sizeof *map+8;
            *bytes=2*(*stride);
            memcpy((UINT8 *)map+*stride,&lower,sizeof lower);
        }
    }
    if (map_case>=14 && map_case<=20) {
        map->PhysicalStart=map_case==20 ? 0xC0000000ULL : 0xD8000000ULL;
        map->NumberOfPages=128*256;
        if (map_case>=15 && map_case<=17) {
            *bytes=2*sizeof *map;
            map->NumberOfPages=80*256;
            map[1]=*map;
            map[1].PhysicalStart+=128*1024*1024;
            map[1].NumberOfPages=(map_case==16?8:64)*256;
        }
    }
    return EFI_SUCCESS;
}
static int corrupt_tree;
#define CHECK(x) do {if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);exit(2);}} while(0)

const UINT8 fs_pe[1]={0}; /* never used by the verified file reader double */
extern EFI_GUID gFdtTableGuid;
EFI_STATUS start_measured_freedom(void);
int inspect_dtb(const void *);
void record_disk_context(const void *, const char *);
extern char freedom_disk_context[];
static char prepared[60];
static EFI_BLOCK_IO_MEDIA bootmedia;
static EFI_BLOCK_IO_PROTOCOL boot,root;
static EFI_LOADED_IMAGE_PROTOCOL li;
static EFI_CONFIGURATION_TABLE fdt;
static int previous,fs,parent,child,provider;
static EFI_DEVICE_PATH_PROTOCOL *path;
static EFI_LOAD_FILE2_PROTOCOL *initrd;
static UINT8 diskpath[46]={4,1,42,0,[42]=127,255,4,0}, filepart[512];
static unsigned loads,starts,installs,unloads,restores;
static const char *last="";
enum Case {DENIED,RETURNED,CONFLICT,CORRUPT,NO_RAM,NO_DTB,FILE_CHANGED,BAD_BIND,BAD_MANIFEST,BAD_SIG,BAD_BOARD};
static enum Case which;
#ifdef CHECK_NATIVE_DISK
#include "check_signed.c"
#endif
void trace(const char *s){last=s;}
BOOLEAN linux_loader_returned(void){
    return !strcmp(last,"LOAD_OUT_NULL") || !strcmp(last,"BLS_OUT_NULL");
}
#ifdef CHECK_NATIVE_DISK
static VOID *private_tree;
void inspect_native_memory(const VOID *,int);
#endif
VOID *AllocatePool(UINTN n){
    VOID *p=malloc(n);
#ifdef CHECK_NATIVE_DISK
    if(n==file_board.bytes+4096) private_tree=p;
#endif
    return p;
}
VOID *AllocateZeroArray(UINTN n,UINTN s){return calloc(n,s);}
VOID *ResizePool(VOID *p,UINTN n){return realloc(p,n);}
void FreePool(VOID *p){
#ifdef CHECK_NATIVE_DISK
    if(p && p==private_tree) {
        private_tree=NULL;
        if(held && (map_case==21 || map_case==24)) {
            inspect_native_memory(p,map_case);
            inspected++;
        }
    }
#endif
    free(p);
}
static void read_bytes(const char *file,UINTN start,void *dst,UINTN len){
    FILE *f=fopen(file,"rb");
    CHECK(f && !fseek(f,start,SEEK_SET) && fread(dst,1,len,f)==len && !fclose(f));
}
static EFI_STATUS EFIAPI pages(EFI_ALLOCATE_TYPE type,EFI_MEMORY_TYPE mem,UINTN n,EFI_PHYSICAL_ADDRESS *a){
    if(type==AllocateAddress) {
#ifdef CHECK_TRANSFER
    if (mem==EfiLoaderCode || backing[0]) {
        CHECK(n && held<2 && mem==(held?EfiLoaderData:EfiLoaderCode));
            CHECK(!(*a&(held?65535:0x1fffff)) && !backing[held]);
            if (!held) {
                codes++;
                if (map_case==44) checked_kernel[0]^=1;
            }
            if (map_case==37 && held) return EFI_OUT_OF_RESOURCES;
            CHECK(!posix_memalign((void **)&backing[held],0x200000,4096*n));
            memset(backing[held],0xa5,4096*n);
        } else
#endif
        CHECK(mem==EfiLoaderData && n>0 && held<2 && !(*a&0x1fffff) && *a>=0x80000000);
        CHECK(*a+4096*n<=0x100000000ULL);
        if (held) CHECK(*a+4096*n<=live[0] || *a>=live[0]+4096*extent[0]);
        if ((map_case==17 && held==1) || map_case==18) return EFI_OUT_OF_RESOURCES;
        live[held]=*a;extent[held++]=n;claimed+=n;
        return EFI_SUCCESS;
    }
    CHECK(type==AllocateAnyPages && (mem==EfiLoaderData || mem==EfiACPIReclaimMemory));
    if(mem==EfiACPIReclaimMemory && which==NO_RAM)return EFI_OUT_OF_RESOURCES;
#ifdef CHECK_NATIVE_DISK
    if (no_pages && n==256) return EFI_OUT_OF_RESOURCES;
    if (n>=256) bulk_pages++;
#endif
    *a=(UINTN)aligned_alloc(4096,4096*n);
#ifdef CHECK_TRANSFER
    if (n==EFI_SIZE_TO_PAGES(file_ramdisk.bytes)) ramdisk_copy=(UINT8 *)(UINTN)*a;
    if (n==EFI_SIZE_TO_PAGES(file_kernel.bytes)) checked_kernel=(UINT8 *)(UINTN)*a;
#endif
    CHECK(*a);
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI release(EFI_PHYSICAL_ADDRESS a,UINTN n){
    if (held && live[held-1]==a) {
        CHECK(n==extent[--held]);
#ifdef CHECK_TRANSFER
        free(backing[held]);
        backing[held]=NULL;
#endif
        return map_case==19?EFI_DEVICE_ERROR:EFI_SUCCESS;
    }
#ifdef CHECK_NATIVE_DISK
    if (map_case==24 && n==256 && held && final_maps)
        inspect_native_memory((const UINT8 *)(UINTN)a+256*1024,124);
    if(n>=256) CHECK(bulk_pages-->0);
#endif
    CHECK(a && n);free((void *)(UINTN)a);return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI raw_read(EFI_BLOCK_IO_PROTOCOL *io,UINT32 id,EFI_LBA lba,UINTN n,VOID *dst){
    CHECK(id==1 && n && !(n%4096) && !(4095&(UINTN)dst));
    if(io==&boot) read_bytes("/boot.img",lba*4096,dst,n);
    else{
        CHECK(io==&root && lba==16 && n==4096);
        read_bytes("/root-superblock",0,dst,n);
    }
#ifdef CHECK_NATIVE_DISK
    if (io==&boot && signed_raw(lba,n,dst)) return EFI_DEVICE_ERROR;
#endif
    if (corrupt_tree && io==&boot && lba==file_board.spans[0].block) ((UINT8 *)dst)[20]^=1;
    return EFI_SUCCESS;
}
EFI_HANDLE metadata_volume(const Binding *v,UINT64 *attr){
    CHECK(!attr);
    if(!memcmp(v->id,part_ARMADA_BOOT.id,16))return &boot;
    CHECK(!memcmp(v->id,part_ARMADA_ROOT.id,16));
    return &root;
}
BOOLEAN same_disk(EFI_HANDLE a,EFI_HANDLE b){return a==&boot && b==&root;}
BOOLEAN on_provisioned_disk(EFI_HANDLE a,const Binding *v){
    return a==&boot && !memcmp(v->id,anchor_part.id,16);
}
EFI_STATUS read_file(EFI_HANDLE h,const char *name,UINTN cap,OABL_BUFFER *b){
    CHECK(h==&boot);
    const char *file=NULL;
    char *k=BootEntryUefiPath(TextOf(expected_kernel));
    char *r=BootEntryUefiPath(TextOf(expected_initrd));
    if(!strcmp(name,k))file="kernel";
    else if(!strcmp(name,r))file="ramdisk";
#ifdef FABL_CURRENT_13
#define SELECTED_DIR "\\armada\\boot\\"
    else if(!strcmp(name,"\\loader\\entries\\ostree-13.conf"))file="bls";
    else if(!strcmp(name,"\\armada\\pending-switch.json"))file="pending";
    else if(!strcmp(name,"\\armada\\finished-switch.json"))file="finished";
#else
#define SELECTED_DIR "\\armada\\recovery\\"
    else if(!strcmp(name,"\\loader\\entries\\ostree-12.conf"))file="bls";
#endif
    else if(!strcmp(name,SELECTED_DIR "binding.bin"))file="binding";
    else if(!strcmp(name,SELECTED_DIR "TB323FU\\manifest.bin"))file="manifest";
    else if(!strcmp(name,SELECTED_DIR "TB323FU\\manifest.sig"))file="signature";
    else if(!strcmp(name,SELECTED_DIR "TB323FU\\board.dtb"))file="board";
    free(k);free(r);CHECK(file);
    b->Len=b->Cap=cap;b->Data=malloc(cap);CHECK(b->Data);
    read_bytes(file,0,b->Data,cap);
    if((which==CORRUPT && !strcmp(file,"kernel")) ||
       (which==BAD_BIND && !strcmp(file,"binding")) ||
       (which==BAD_MANIFEST && !strcmp(file,"manifest")) ||
       (which==BAD_SIG && !strcmp(file,"signature")) ||
       (which==BAD_BOARD && !strcmp(file,"board")))b->Data[cap-1]^=1;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI protocol(EFI_HANDLE h,EFI_GUID *g,VOID **out,
                                  EFI_HANDLE agent,EFI_HANDLE controller,UINT32 mode){
    CHECK(agent==&parent && !controller && mode==EFI_OPEN_PROTOCOL_GET_PROTOCOL);
    if((h==&boot||h==&root) && g==&gEfiBlockIoProtocolGuid)*out=h;
    else if(h==&boot && g==&gEfiSimpleFileSystemProtocolGuid)*out=&fs;
    else if(h==&boot && g==&gEfiDevicePathProtocolGuid)*out=diskpath;
    else if(h==&child && g==&gEfiLoadedImageProtocolGuid)*out=&li;
    else if(h==&provider && g==&gEfiLoadFile2ProtocolGuid)*out=initrd;
#ifdef CHECK_TRANSFER
    else if(h==&queue && !memcmp(g,&queue_guid,sizeof queue_guid))*out=&queue;
#endif
    else return EFI_NOT_FOUND;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI locate(EFI_GUID *g,EFI_DEVICE_PATH_PROTOCOL **p,EFI_HANDLE *h){
#ifdef CHECK_NATIVE_DISK
    if(g==&gEfiBlockIoProtocolGuid) {
        CHECK(!memcmp(*p,diskpath,42));
        *h=map_case==34?&root:&boot;
        *p=(void *)((UINT8 *)*p+42);
        return EFI_SUCCESS;
    }
#endif
    if(g==&gEfiSimpleFileSystemProtocolGuid){
        CHECK(!memcmp(*p,diskpath,42));*h=&boot;
        *p=(void *)((UINT8 *)*p+42);
    }else{
        CHECK(g==&gEfiLoadFile2ProtocolGuid);
        if(!initrd && which!=CONFLICT)return EFI_NOT_FOUND;
        if(initrd)CHECK(!memcmp(*p,path,24));
        *h=&provider;*p=(void *)((UINT8 *)*p+20);
    }
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI add(EFI_HANDLE *h,...){
    va_list v;va_start(v,h);
    CHECK(!*h && !initrd && va_arg(v,EFI_GUID*)==&gEfiDevicePathProtocolGuid);
    path=va_arg(v,void *);
    CHECK(va_arg(v,EFI_GUID*)==&gEfiLoadFile2ProtocolGuid);
    initrd=va_arg(v,EFI_LOAD_FILE2_PROTOCOL *);
    CHECK(!va_arg(v,void *));va_end(v);
    *h=&provider;installs++;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI remove_rd(EFI_HANDLE h,...){
    va_list v;va_start(v,h);
    CHECK(h==&provider && va_arg(v,EFI_GUID*)==&gEfiLoadFile2ProtocolGuid);
    CHECK(va_arg(v,EFI_LOAD_FILE2_PROTOCOL*)==initrd);
    CHECK(va_arg(v,EFI_GUID*)==&gEfiDevicePathProtocolGuid && va_arg(v,void *)==path);
    CHECK(!va_arg(v,void *));va_end(v);
    initrd=NULL;path=NULL;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI table(EFI_GUID *guid,VOID *data){
    CHECK(guid==&gFdtTableGuid && data);
    if(which==NO_DTB)return EFI_OUT_OF_RESOURCES;
    if(data==&previous)restores++;
    else CHECK(fdt.VendorTable==&previous && inspect_dtb(data));
    fdt.VendorTable=data;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI load(BOOLEAN policy,EFI_HANDLE from,EFI_DEVICE_PATH_PROTOCOL *dp,
                              VOID *buf,UINTN n,EFI_HANDLE *out){
#ifdef CHECK_NATIVE_DISK
    CHECK(0 && "native disk checks must not call LoadImage");
#else
    CHECK(!strncmp(freedom_disk_context,"v1/",3) && strlen(freedom_disk_context)==54);
    if (which==DENIED) strcpy(prepared,freedom_disk_context);
    else CHECK(!strcmp(prepared,freedom_disk_context));
#endif
    UINT8 hash[32],*tail=(UINT8 *)dp+42;
    CHECK(!policy && from==&parent && !memcmp(dp,diskpath,42) && !loads++);
#ifdef FABL_CURRENT_13
    CHECK(!buf && !n);
    n=file_kernel.bytes;
    buf=malloc(n);
    CHECK(buf);
    read_bytes("kernel",0,buf,n);
#endif
    CHECK(n==file_kernel.bytes);Sha256(buf,n,hash);
    CHECK(!memcmp(hash,file_kernel.sha256,32));
    char *k=BootEntryUefiPath(TextOf(expected_kernel));
    UINTN bytes=tail[2]+256u*tail[3];
    CHECK(bytes+4<=sizeof filepart && bytes==4+2*(strlen(k)+1));
    for(UINTN i=0;i<=strlen(k);i++)CHECK(tail[4+2*i]==(UINT8)k[i] && !tail[5+2*i]);
    CHECK(!memcmp(tail+bytes,gUefiEndNode,4));free(k);
    if(which==DENIED){
#ifdef FABL_CURRENT_13
        free(buf);
#endif
        *out=NULL;return EFI_ACCESS_DENIED;
    }
#ifdef FABL_CURRENT_13
    if(which==FILE_CHANGED)((UINT8 *)buf)[n-1]^=1;
#endif
    memcpy(filepart,tail,bytes+4);
    // The test never executes the kernel. StartImage inspects only metadata.
    li=(EFI_LOADED_IMAGE_PROTOCOL){.ParentHandle=&parent,.SystemTable=gST,.DeviceHandle=&boot,
        .ImageCodeType=EfiLoaderCode,.ImageBase=buf,.ImageSize=ReadLe32((UINT8 *)buf+144),
        .FilePath=(void *)filepart};
    *out=&child;return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI start(EFI_HANDLE image,UINTN *exit_size,CHAR16 **data){
    CHECK(which==RETURNED && image==&child && !starts++ && !*exit_size && !*data);
    CHECK(fdt.VendorTable!=&previous && inspect_dtb(fdt.VendorTable));
    CHECK(li.LoadOptionsSize>2 && !(li.LoadOptionsSize&1) && li.LoadOptions);
    CHAR16 *u=li.LoadOptions;
    char a[2048];UINTN n=li.LoadOptionsSize/2;
    CHECK(n<sizeof a && !u[n-1]);
    for(UINTN i=0;i<n;i++){CHECK(u[i]<128);a[i]=u[i];}
    CHECK(strlen(a)+1==n && strstr(a,expected_commit));
    CHECK(strstr(a,"systemd.mask=armada-update-confirm.service") &&
          strstr(a,"systemd.mask=armada-linux-recovery.service") &&
          strstr(a,"systemd.mask=armada-edl-root-grow.service"));
    record_disk_context(fdt.VendorTable,a);
    UINT8 media[24]={4,3,20,0,0x27,0xe4,0x68,0x55,0xfc,0x68,0x3d,0x4f,
        0xac,0x74,0xca,0x55,0x52,0x31,0xcc,0x68,127,255,4,0};
    EFI_DEVICE_PATH_PROTOCOL *rest=(void*)media;
    EFI_HANDLE h=NULL;
    CHECK(locate(&gEfiLoadFile2ProtocolGuid,&rest,&h)==EFI_SUCCESS && h==&provider);
    UINTN len=0;
    CHECK(initrd->LoadFile(initrd,rest,FALSE,&len,NULL)==EFI_BUFFER_TOO_SMALL && len==file_ramdisk.bytes);
    UINT8 *copy=malloc(len), hash[32];CHECK(copy);
    CHECK(initrd->LoadFile(initrd,rest,FALSE,&len,copy)==EFI_SUCCESS && len==file_ramdisk.bytes);
    Sha256(copy,len,hash);CHECK(!memcmp(hash,file_ramdisk.sha256,32));free(copy);
    printf("verified on mock entry: kernel=%u initrd=%u optionsUnits=%zu\n",
        file_kernel.bytes,file_ramdisk.bytes,(size_t)n);
    return EFI_ABORTED;
}
static EFI_STATUS EFIAPI unload(EFI_HANDLE h){
    CHECK(h==&child && !unloads++ && !starts);return EFI_SUCCESS;
}
static void one(enum Case c,EFI_STATUS status,unsigned want_load,unsigned want_start,unsigned want_rd){
    which=c;loads=starts=installs=unloads=restores=0;last="";
    EFI_STATUS rc=start_measured_freedom();
    if(rc!=status)fprintf(stderr,"case=%d stage=%s status=%016llx\n",c,last,(unsigned long long)rc);
    CHECK(rc==status && loads==want_load && starts==want_start && installs==want_rd);
    CHECK(unloads==want_load-want_start-(c==DENIED) && restores==want_start);
    CHECK(!initrd && !path && fdt.VendorTable==&previous);
#ifdef FABL_CURRENT_13
    free(li.ImageBase);
    li.ImageBase=NULL;
#endif
    if(c==CORRUPT || c>=BAD_BIND) CHECK(!strcmp(freedom_disk_context,"none"));
}
#ifdef CHECK_TRANSFER
#include "check_transfer.c"
#endif
int main(void){
    EFI_BOOT_SERVICES bs={.AllocatePages=pages,.FreePages=release,.OpenProtocol=protocol,.GetMemoryMap=memory_map,
        .LocateDevicePath=locate,.InstallMultipleProtocolInterfaces=add,
        .UninstallMultipleProtocolInterfaces=remove_rd,.InstallConfigurationTable=table,
        .LoadImage=load,.StartImage=start,.UnloadImage=unload};
    EFI_SYSTEM_TABLE st={.BootServices=&bs,.ConfigurationTable=&fdt,.NumberOfTableEntries=1};
    UefiInit(&parent,&st);
    fdt=(EFI_CONFIGURATION_TABLE){.VendorGuid=gFdtTableGuid,.VendorTable=&previous};
    bootmedia=(EFI_BLOCK_IO_MEDIA){.LogicalPartition=TRUE,.MediaPresent=TRUE,.MediaId=1,
        .BlockSize=4096,.LastBlock=part_ARMADA_BOOT.blocks-1};
    rootmedia=bootmedia;rootmedia.LastBlock=part_ARMADA_ROOT.blocks-1;
    boot=(EFI_BLOCK_IO_PROTOCOL){.Media=&bootmedia,.ReadBlocks=raw_read};
    root=(EFI_BLOCK_IO_PROTOCOL){.Media=&rootmedia,.ReadBlocks=raw_read};
#ifdef CHECK_NATIVE_DISK
    bs.LocateProtocol=auth_protocol;
#ifdef CHECK_TRANSFER
    test_transfer(&bs);
#else
    test_signed_disk();
#endif
    return 0;
#endif
    RamPartitionEntry banks[]={{0x80000000,0x80000000},{0x100000000ULL,0x380000000ULL}};
    UINT32 count=0;
    CHECK(arm64_disk_tree(banks,2,&count)=='T' && count==24);
    CHECK(arm64_window_result=='P');
    CHECK(arm64_low_mib==2048 && arm64_layout=='C' && arm64_pages=='P' && !held);
    for (map_case=1;map_case<=13;map_case++) {
        CHECK(arm64_disk_tree(banks,2,&count)=='T' && count==24);
        CHECK(arm64_window_result=="-NNNMMMNXMMPMP"[map_case]);
        CHECK(!held);
        if (map_case==3) CHECK(arm64_high_mib==2048 && arm64_low_mib==0 && arm64_layout=='K');
        if (map_case==7) CHECK(arm64_classic=='P' && arm64_layout=='C' && arm64_pages=='P');
    }
    for (;map_case<=20;map_case++) {
        claimed=0;
        CHECK(arm64_disk_tree(banks,2,&count)=='T' && count==24);
        printf("layout case %d filter=%c classic=%c low=%u layout=%c pages=%c claimed=%lu\n",
               map_case,arm64_window_result,arm64_classic,(unsigned)arm64_low_mib,
               arm64_layout,arm64_pages,(unsigned long)claimed*4096);
        // A signed reservation splits case 20. Only the smaller #13 ramdisk fits.
        int small=map_case==20 && file_kernel.bytes==78612992;
        CHECK(arm64_layout==(small?'S':"CSRSCCR"[map_case-14]) && arm64_window_result=='N');
        CHECK(arm64_pages==(small?'P':"PP-DDF-"[map_case-14]) && !held);
        if (map_case==14 || map_case==15)
            CHECK(4096*claimed==(file_kernel.bytes==78612992 ? 103350272 : 123273216));
    }
    map_case=0;
    corrupt_tree=1;
    CHECK(arm64_disk_tree(banks,2,&count)=='S' && count==0);
    CHECK(arm64_window_result=='-');
    corrupt_tree=0;
    bootmedia.MediaPresent=FALSE;
    CHECK(arm64_disk_tree(banks,2,&count)=='D' && count==0);
    bootmedia.MediaPresent=TRUE;
    CHECK(!loads && !starts && !installs && !unloads && !restores);
    puts("Native DTB memory: signed board copy, tampered board, absent media, 21 map checks incl. compact/split and cleanup; no child started");
#ifdef CHECK_NATIVE_TREE_ONLY
    return 0;
#endif
    one(DENIED,EFI_ACCESS_DENIED,1,0,0);
    one(RETURNED,EFI_ABORTED,1,1,1);
    FILE *measured=fopen("measurement","w");
    CHECK(measured && fprintf(measured,"%s",prepared)==54 && !fclose(measured));
#ifdef FABL_CURRENT_13
    one(CONFLICT,EFI_ALREADY_STARTED,1,0,0);
    one(FILE_CHANGED,EFI_COMPROMISED_DATA,1,0,0);
#else
    one(CONFLICT,EFI_ALREADY_STARTED,0,0,0);
#endif
    one(CORRUPT,EFI_CRC_ERROR,0,0,0);
    one(NO_RAM,EFI_OUT_OF_RESOURCES,1,0,1);
    one(NO_DTB,EFI_OUT_OF_RESOURCES,1,0,1);
    for(enum Case c=BAD_BIND;c<=BAD_BOARD;c++){
        one(c,EFI_CRC_ERROR,0,0,0);
        CHECK(!strcmp(last,"LINUX_DISK_SOURCE"));
    }
#ifdef FABL_CURRENT_13
    puts("PASS 11 signed handoff cases including a changed kernel on exact file reread, no kernel executed");
#else
    puts("PASS 10 signed handoff cases with Boot Services doubles, no kernel executed");
#endif
    return 0;
}
