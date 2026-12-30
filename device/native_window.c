// SPDX-License-Identifier: GPL-3.0-only
#include "boot_disk_memory.h"
#include "initrd.h"
#include "stage_sizes.h"
#include "native_disk.h"
#ifdef FABL_DISK_KERNEL
#include "boot_disk_kernel.h"
#endif

_Static_assert(KSHIM_WINDOW_BYTES==270794752, "unexpected kShimC layout");

static int address_is(const void *dt,int node,const char *name,uint64_t value) {
    int n=0;
    const uint8_t *p=fdt_getprop(dt,node,name,&n);
    if (!p || n!=8) return 0;
    uint64_t readback=0;
    for (int i=0;i<n;i++) readback=(readback<<8)|p[i];
    return readback==value;
}

char fabl_native_range(const void *dt,size_t cap,uint64_t lo,uint64_t hi,
                       uint64_t bytes,uint64_t cut,uint64_t skip,uint64_t *start) {
    const uint64_t ceiling=1ULL<<32;
    if (!bytes || bytes>KSHIM_WINDOW_BYTES || cut>ceiling || skip>ceiling-cut) return 'M';
    if (lo>=hi || hi>ceiling || hi-lo<bytes) return 'N';
    const struct dt_range outside[]={{0,lo},{hi,ceiling-hi},{cut,skip}};
    uint64_t base=0;
    int rc=kshim_disk_boot_find_memory(dt,cap,bytes,outside,3,&base);
    if (rc==-2) return 'X';
    if (rc || base<lo || base>hi-bytes || (base&0x1fffff) ||
        (skip && cut<base+bytes && base<cut+skip)) return 'M';
    *start=base;
    return 'P';
}

#ifdef FABL_DISK_KERNEL
int fabl_prepare_image(void *base,size_t size,size_t capacity,uint64_t expected) {
    uint64_t entry=0,span=0;
    return !kshim_disk_prepare_kernel(base,size,capacity,&entry,&span) &&
           entry==(uintptr_t)base && span==expected;
}

int fabl_check_handoff_tree(const void *dt,size_t cap,uint64_t rd,uint64_t bytes) {
    if (dt_validate(dt,cap)) return 0;
    int n=fdt_path_offset(dt,"/chosen");
    return n>=0 && address_is(dt,n,"linux,initrd-start",rd) &&
           address_is(dt,n,"linux,initrd-end",rd+bytes);
}
#endif

// Only the private DT copy is writable. The proposed addresses are integers.
char fabl_native_initrd(void *dt,size_t cap,uint64_t base,uint64_t kernel,
                        uint64_t start,uint64_t ramdisk) {
    if (!kernel || kernel>KSHIM_KERNEL_CAP || !ramdisk || ramdisk>KSHIM_INITRD_CAP ||
        cap>KSHIM_DTB_CAP) return 'I';
    if (kshim_initrd_apply_disk(dt,cap,base+KSHIM_KERNEL_OFFSET,kernel,start,ramdisk) ||
        dt_validate(dt,cap)) return 'I';
    int chosen=fdt_path_offset(dt,"/chosen"),len=0;
    if (chosen<0 || !address_is(dt,chosen,"linux,initrd-start",start) ||
        !address_is(dt,chosen,"linux,initrd-end",start+ramdisk) ||
        fdt_getprop(dt,chosen,"kshim,initrd-entry",&len) || len!=-FDT_ERR_NOTFOUND) return 'I';
    return 'P';
}

// Only measure coverage. Neither the signed reservations nor the system map
// may be edited as part of this check.
int fabl_disk_coverage(const void *tree,size_t cap,DiskCoverage *out) {
    struct dt_range ranges[128];
    bool nomap[128];
    size_t count=0;
    if (!out || dt_validate(tree,cap) ||
        dt_reservations(tree,ranges,nomap,128,&count)) return -1;
    out->examined=out->runtime_gap=out->reserved_gap=0;
    out->count=count;
    for (size_t i=0;i<count;i++) {
        const uint64_t base=ranges[i].base,bytes=ranges[i].size;
        if (!bytes || base>UINT64_MAX-bytes) return -1;
        size_t j=i;
        while (j && out->fixed[j-1].lo>base) {
            out->fixed[j]=out->fixed[j-1];
            j--;
        }
        out->fixed[j]=(MemorySpan){base,base+bytes};
    }
    return 0;
}

// Input intervals have already been clipped to disjoint RAM banks.
void fabl_disk_compare(DiskCoverage *c,uint64_t lo,uint64_t hi,int runtime) {
    if (lo>=hi) return;
    c->examined+=hi-lo;
    uint64_t *gap=runtime?&c->runtime_gap:&c->reserved_gap;
    for (size_t i=0;i<c->count && lo<hi;i++) {
        const MemorySpan r=c->fixed[i];
        if (r.hi<=lo) continue;
        if (r.lo>=hi) break;
        if (r.lo>lo) *gap+=r.lo-lo;
        lo=r.hi;
    }
    if (hi>lo) *gap+=hi-lo;
}
