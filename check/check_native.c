/* SPDX-License-Identifier: GPL-3.0-only */
/* Run the original disk validators on private host buffers, never execute Image. */
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "boot_disk_kernel.h"
#include "boot_disk_memory.h"
#include "dt_handoff.h"
#include "initrd.h"
#include "stage_sizes.h"

#define MIB (1024u * 1024u)
static uint64_t saved[DT_MEMORY_SNAPSHOT_BYTES / 8],overlay[DT_MEMORY_OVERLAY_BYTES / 8];
static uint64_t tree[KSHIM_DTB_CAP/8],board[MIB/8],runtime[8192/8];

static size_t bytes(const char *name) {
    struct stat s;
    assert(!stat(name,&s) && S_ISREG(s.st_mode) && s.st_size>0);
    return s.st_size;
}

static size_t get(const char *name,void *dst,size_t capacity) {
    size_t len=bytes(name);
    FILE *file=fopen(name,"rb");
    assert(file && len<=capacity && fread(dst,1,len,file)==len);
    assert(fgetc(file)==EOF && !ferror(file));
    assert(!fclose(file));
    return len;
}

static int describe(const void *dt) {
    int node,empty=0,used=0;
    uint64_t total=0;
    fdt_for_each_subnode(node,dt,0) {
        const char *type=dt_string(dt,node,"device_type");
        if (!type || strcmp(type,"memory") || !dt_available(dt,node)) continue;
        uint64_t start,len;
        for (int i=0;!dt_raw_reg(dt,node,i,&start,&len);i++) {
            if (!len) {empty++;continue;}
            assert(total<=UINT64_MAX-len);
            total+=len;
            used++;
        }
    }
    int r=fdt_path_offset(dt,"/reserved-memory"),children=0;
    if (r>=0) fdt_for_each_subnode(node,dt,r) children++;
    printf("banks=%d empty=%d bytes=%" PRIu64 " reservedChildren=%d memreserve=%d\n",
           used,empty,total,children,fdt_num_mem_rsv(dt));
    return used;
}

static uint64_t read_address(int node,const char *key) {
    int len=0;
    const void *value=fdt_getprop(tree,node,key,&len);
    fdt64_t v;
    assert(value && len==sizeof v);
    memcpy(&v,value,sizeof v);
    return fdt64_to_cpu(v);
}

// Synthetic RAM with a zero-size entry and one extra firmware reservation.
// No address here comes from the tablet or is used to access host memory.
static void test_layout(size_t size,uint64_t effective,size_t rd) {
    assert(!fdt_create_empty_tree(runtime,sizeof runtime));
    assert(!fdt_setprop_u32(runtime,0,"#address-cells",2));
    assert(!fdt_setprop_u32(runtime,0,"#size-cells",2));
    int mem=fdt_add_subnode(runtime,0,"memory");
    assert(mem>0 && !fdt_setprop_string(runtime,mem,"device_type","memory"));
    fdt64_t cells[]={cpu_to_fdt64(512*MIB),cpu_to_fdt64(1024*MIB),0,0};
    assert(!fdt_setprop(runtime,mem,"reg",cells,sizeof cells));
    assert(!fdt_add_mem_rsv(runtime,512*MIB,2*MIB));
    assert(!fdt_pack(runtime));
    assert(!dt_memory_capture(runtime,sizeof runtime,saved,sizeof saved));
    assert(!dt_memory_apply(saved,sizeof saved,board,size,tree,sizeof tree,overlay,sizeof overlay));
    assert(describe(tree)==1);
    struct dt_range ranges[128];
    bool nomap[128];
    size_t used=0;
    assert(!dt_reservations(tree,ranges,nomap,128,&used));
    int retained=0;
    for (size_t i=0;i<used;i++)
        if (ranges[i].base==512*MIB && ranges[i].size==2*MIB) retained++;
    assert(retained==1);
    uint64_t base=0;
    assert(!kshim_disk_boot_find_memory(tree,sizeof tree,KSHIM_WINDOW_BYTES,NULL,0,&base));
    assert(!(base%(2*MIB)) && base>=514*MIB && base+KSHIM_WINDOW_BYTES<=1536*MIB);
    const uint64_t start=base+KSHIM_KERNEL_OFFSET,initrd=base+KSHIM_INITRD_OFFSET;
    assert(effective<=KSHIM_KERNEL_CAP && rd<=KSHIM_INITRD_CAP && size<=KSHIM_DTB_CAP);
    assert(kshim_initrd_apply_disk(tree,sizeof tree,start,effective,start,rd)<0);
    assert(kshim_initrd_apply_disk(tree,sizeof tree,start,effective,initrd+1,rd)<0);
    assert(kshim_initrd_apply_disk(tree,sizeof tree,start,effective,512*MIB,rd)<0);
    assert(!kshim_initrd_apply_disk(tree,sizeof tree,start,effective,initrd,rd));
    assert(!dt_validate(tree,sizeof tree));
    int chosen=fdt_path_offset(tree,"/chosen");
    assert(chosen>=0 && !fdt_getprop(tree,chosen,"kshim,initrd-entry",NULL));
    assert(read_address(chosen,"linux,initrd-start")==initrd);
    assert(read_address(chosen,"linux,initrd-end")==initrd+rd);
    assert(!strcmp(dt_string(tree,chosen,"armada,release-commit"),
                   dt_string(board,fdt_path_offset(board,"/chosen"),"armada,release-commit")));
    printf("fixture: window=%llu runtime reservation retained, initrd readback OK, 3 negatives OK\n",
           (unsigned long long)KSHIM_WINDOW_BYTES);
}

// Replay the native menu's case 21 with kShimC's actual capture and overlay.
// The runtime input here contains only RAM, no board nodes or reservations.
static void test_projection(void) {
    static uint64_t view[MIB/8];
    static uint8_t pages[0x80000];
    size_t size=get("board",board,sizeof board);
    size_t bytes=get("memory-view.dtb",view,sizeof view);
    assert(!dt_validate(view,bytes) && !dt_validate(board,size));
    int len=0,n=fdt_path_offset(view,"/memory");
    const void *reg=fdt_getprop(view,n,"reg",&len);
    assert(reg && len>0 && !(len%16) && len<=64*16);
    assert(!fdt_create_empty_tree(runtime,sizeof runtime));
    assert(!fdt_setprop_u32(runtime,0,"#address-cells",2));
    assert(!fdt_setprop_u32(runtime,0,"#size-cells",2));
    int m=fdt_add_subnode(runtime,0,"memory");
    assert(m>0 && !fdt_setprop_string(runtime,m,"device_type","memory"));
    assert(!fdt_setprop(runtime,m,"reg",reg,len) && !fdt_pack(runtime));
    assert(!dt_memory_capture(runtime,sizeof runtime,saved,sizeof saved));
    assert(!dt_memory_apply(saved,sizeof saved,board,size,tree,sizeof tree,overlay,sizeof overlay));
    int got=0;
    const void *merged=fdt_getprop(tree,fdt_path_offset(tree,"/memory"),"reg",&got);
    assert(merged && got==len && !memcmp(merged,reg,len));
    struct dt_range fixed[128],after[128];
    bool nomap[128],flags[128];
    size_t count=0,total=0;
    assert(!dt_reservations(board,fixed,nomap,128,&count) && count==24);
    assert(!dt_reservations(tree,after,flags,128,&total) && count==total);
    const uint64_t lo=0x80000000ULL,hi=0x100000000ULL;
    for (size_t i=0;i<count;i++) {
        assert(fixed[i].base==after[i].base && fixed[i].size==after[i].size);
        assert(nomap[i] && flags[i]);
        uint64_t first=fixed[i].base,end=first+fixed[i].size;
        if (first>=hi || end<=lo) continue;
        if (first<lo) first=lo;
        if (end>hi) end=hi;
        for (uint64_t p=(first-lo)/4096;p<(end-lo+4095)/4096;p++) pages[p]=1;
    }
    for (int i=0;i<len/16;i++) {
        uint64_t a,b;
        assert(!dt_raw_reg(view,n,i,&a,&b) && a>=lo && a<hi && b && b<=hi-a);
        assert(!((a|b)&4095));
        for (uint64_t p=(a-lo)/4096;p<(a+b-lo)/4096;p++) {
            assert(!pages[p]);
            pages[p]=2;
        }
    }
    for (size_t i=0;i<sizeof pages;i++) assert(pages[i]);
    assert(!strcmp(dt_string(tree,fdt_path_offset(tree,"/chosen"),"armada,release-commit"),
                   dt_string(view,fdt_path_offset(view,"/chosen"),"armada,release-commit")));
    assert(describe(tree)==len/16);
    printf("kShimC capture/apply: RAM-only input matched, %zu no-map ranges retained, %zu pages checked\n",
           total,sizeof pages);
}

int main(int argc,char **argv) {
    if (argc==2 && !strcmp(argv[1],"projection")) {
        test_projection();
        return 0;
    }
    assert(argc==1);
    const size_t capacity=KSHIM_KERNEL_CAP;
    unsigned char *image=aligned_alloc(2*MIB,capacity);
    assert(image);
    size_t len=get("kernel",image,capacity),size=get("board",board,sizeof board);
    size_t rd=bytes("ramdisk");
    uint64_t addr=0,effective=0;
    memset(image+len,0xa5,capacity-len);
    assert(!kshim_disk_prepare_kernel(image,len,capacity,&addr,&effective));
    assert(addr>=(uintptr_t)image && effective>=len && addr+effective<=(uintptr_t)image+capacity);
    for (size_t i=len;i<effective;i++) assert(!((unsigned char *)(uintptr_t)addr)[i]);
    printf("Image=%zu offset=%" PRIu64 " effective=%" PRIu64 " zeroTail=%" PRIu64
           " initrd=%zu dtb=%zu\n",len,addr-(uintptr_t)image,effective,effective-len,rd,size);
    assert(kshim_disk_prepare_kernel(image+1,len-1,capacity-1,&addr,&effective));
    free(image);
    assert(!dt_validate(board,size));
    int active=describe(board);
    int rc=dt_memory_capture(board,size,saved,sizeof saved);
    printf("staticCapture=%d (%s) step=%s\n",rc,fdt_strerror(rc),dt_handoff_failure_detail());
    assert(!active && rc==-FDT_ERR_NOTFOUND);
    test_layout(size,effective,rd);
    return 0;
}
