// SPDX-License-Identifier: MIT
// TB323FU Android compatibility. The original kshim rule is deliberately
// restricted to the final, normal-boot FDT, never a partition or a Linux DTB.
#include "touch_fixup.h"
#include <libfdt.h>

static uint32_t le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

int touch_window(uint64_t base, uint64_t length, const uint8_t *init,
                 const uint8_t *vendor, AndroidWindow *result) {
    if (!init || !vendor || !result || base < 0x80000000ULL ||
        base >= 0x100000000ULL || length < (64u<<20) || length > (1024u<<20) ||
        (base|length) % TB_PAGE || base+length > 0x100000000ULL ||
        memcmp(init,"ANDROID!",8) || le32(init+40)!=4 || le32(init+8) ||
        memcmp(vendor,"VNDRBOOT",8) || le32(vendor+8)!=4 ||
        le32(vendor+12)!=TB_PAGE) return 0;
    uint64_t init_size=le32(init+12), vendor_size=le32(vendor+24);
    if (!init_size || init_size > (8u<<20)-TB_PAGE || !vendor_size ||
        vendor_size > (96u<<20)-TB_PAGE) return 0;
    // BootLinux rounds the generic ramdisk first, then the combined length.
    uint64_t ram=((init_size+TB_PAGE-1) & ~(uint64_t)(TB_PAGE-1)) + vendor_size;
    ram=((ram+TB_PAGE-1) & ~(uint64_t)(TB_PAGE-1)) + TB_PAGE;
    if (length<=ram+TB_DT_WINDOW+TB_PAGE+(32u<<20)) return 0;
    result->end=base+length;
    result->initrd=result->end-ram;
    result->tree=result->initrd-TB_DT_WINDOW-TB_PAGE;
    return 1;
}

static int enabled(const void *dt, int node) {
    int n;
    const char *s=fdt_getprop(dt,node,"status",&n);
    if (!s) return n==-FDT_ERR_NOTFOUND;
    return (n==5 && !memcmp(s,"okay",5)) || (n==3 && !memcmp(s,"ok",3));
}

static uint64_t addr(const void *dt,int chosen,const char *key) {
    int n;
    const uint8_t *p=fdt_getprop(dt,chosen,key,&n);
    if (!p || n!=8) return 0;
    uint64_t out=0;
    for (unsigned i=0;i<8;i++) out=(out<<8)|p[i];
    return out;
}

int touch_apply(void *dt, size_t capacity, const AndroidWindow *window) {
    if (!dt || !window || capacity<sizeof(struct fdt_header) ||
        fdt_check_header(dt) || fdt_version(dt)!=17 ||
        fdt_totalsize(dt)>capacity || fdt_totalsize(dt)<sizeof(struct fdt_header) ||
        fdt_off_dt_struct(dt)>fdt_totalsize(dt) ||
        fdt_size_dt_struct(dt)>fdt_totalsize(dt)-fdt_off_dt_struct(dt) ||
        fdt_off_dt_strings(dt)>fdt_totalsize(dt) ||
        fdt_size_dt_strings(dt)>fdt_totalsize(dt)-fdt_off_dt_strings(dt)) return -1;
    int chosen=fdt_path_offset(dt,"/chosen");
    if (chosen<0 || !window->initrd ||
        addr(dt,chosen,"linux,initrd-start")!=window->initrd) return -1;
    uint64_t end=addr(dt,chosen,"linux,initrd-end");
    if (end<=window->initrd || end>window->end) return -1;
    int parent=fdt_path_offset(dt,"/soc/qcom,qupv3_4_geni_se@1ac0000/spi@1a80000");
    if (parent<0 || !enabled(dt,parent)) return -1;
    int child=fdt_subnode_offset(dt,parent,"novatek@0");
    if (child<0 || !enabled(dt,child) ||
        fdt_node_check_compatible(dt,child,"novatek,NVT-ts-spi")) return -1;
    int n;
    const fdt32_t *reg=fdt_getprop(dt,child,"reg",&n);
    if (!reg || n!=4 || fdt32_to_cpu(*reg)!=0) return -1;
    const fdt32_t *freq=fdt_getprop(dt,parent,"spi-max-frequency",&n);
    if (!freq || n!=4) return -1;
    if (fdt32_to_cpu(*freq)==4800000) return 0;
    if (fdt32_to_cpu(*freq)!=19200000) return -1;
    if (fdt_setprop_inplace_u32(dt,parent,"spi-max-frequency",4800000)) return -1;
#ifdef OABL_UEFI
    // Only one aligned 32-bit cell changed. No firmware calls at OS handoff.
    __asm__ volatile ("dc cvac, %0\n\tdsb sy" :: "r"(freq) : "memory");
#endif
    return 1;
}
