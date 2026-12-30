// SPDX-License-Identifier: GPL-3.0-or-later
#include "firmware.h"
#include <libfdt.h>
#include "bindings.h"
#include <stdio.h>
#include <stdlib.h>
typedef struct {UINT32 block,count;} Span;
typedef struct {UINT32 bytes;UINT8 sha256[32];Span spans[2];} FileRef;
#include "freedom_profile.h"
static int equal(const void *dt,int n,const char *prop,const char *value,UINTN size){
    int len;
    const char *p=fdt_getprop(dt,n,prop,&len);
    return p && len==(int)size && !CompareMem(p,value,size);
}
int inspect_dtb(const void *dt){
    int n=fdt_path_offset(dt,"/chosen");
    return n>=0 && !fdt_check_header(dt) && !fdt_node_check_compatible(dt,0,"lenovo,baldur")
        && equal(dt,n,"armada,release-commit",expected_commit,sizeof expected_commit)
        && equal(dt,n,"armada,root-medium","internal",sizeof "internal")
        && equal(dt,n,"armada,boot-stage","os",sizeof "os")
        && equal(dt,n,"armada,boot-source","armada_boot",sizeof "armada_boot")
        && equal(dt,n,"bootargs",disk_arguments,sizeof disk_arguments)
        && !fdt_getprop(dt,n,"kshim,initrd-entry",NULL)
        && !fdt_getprop(dt,n,"armada,boot-witness",NULL)
        && !fdt_getprop(dt,n,"armada,boot-recovery",NULL)
        && !fdt_getprop(dt,n,"armada,boot-recovery-version",NULL)
        && !fdt_getprop(dt,n,"armada,update-transaction",NULL)
        && !fdt_getprop(dt,n,"armada,fabl-selection",NULL)
        && !fdt_getprop(dt,n,"armada,fabl-trial",NULL)
        && !fdt_getprop(dt,n,"linux,initrd-start",NULL) && !fdt_getprop(dt,n,"linux,initrd-end",NULL);
}

// Only the test double can export these bytes. No code runs from the image.
static void save(const char *name,const void *data,size_t bytes){
    FILE *out=fopen(name,"wb");
    if(!out || fwrite(data,1,bytes,out)!=bytes || fclose(out)) abort();
}
void record_disk_context(const void *dt,const char *args){
    int n=fdt_path_offset(dt,"/chosen"),len;
    const char *value=fdt_getprop(dt,n,"armada,boot-source",&len);
    if(value) save("source",value,len);
    value=fdt_getprop(dt,n,"bootargs",&len);
    if(value) save("args-from-dt",value,len);
    save("cmdline",args,AsciiStrLen(args));
    save("tree",dt,fdt_totalsize(dt));
}

#ifdef CHECK_NATIVE_DISK
void inspect_handoff(const void *dt,UINT64 kernel,UINT64 image,UINT64 rd,UINT64 extent) {
    int chosen=fdt_path_offset(dt,"/chosen"),len=0;
    UINT64 start=cpu_to_fdt64(rd),end=cpu_to_fdt64(rd+file_ramdisk.bytes);
    if (fdt_check_header(dt) || fdt_totalsize(dt)>256*1024 ||
        fdt_totalsize(dt)!=fdt_off_dt_strings(dt)+fdt_size_dt_strings(dt) ||
        !equal(dt,chosen,"armada,boot-stage","os",sizeof "os") ||
        !equal(dt,chosen,"armada,root-medium","internal",sizeof "internal") ||
        fdt_getprop(dt,chosen,"armada,boot-recovery-version",NULL) ||
        !equal(dt,chosen,"armada,boot-source","armada_boot",sizeof "armada_boot") ||
        !equal(dt,chosen,"linux,initrd-start",(const char *)&start,8) ||
        !equal(dt,chosen,"linux,initrd-end",(const char *)&end,8)) abort();
#ifdef FABL_CURRENT_13
    if (fdt_getprop(dt,chosen,"armada,boot-recovery",NULL)) abort();
#else
    if (!equal(dt,chosen,"armada,boot-recovery","",1)) abort();
#endif
    int node=fdt_path_offset(dt,"/reserved-memory"),child,count=0;
    fdt_for_each_subnode(child,dt,node) count++;
    if (count!=24) abort();
    UINT64 pairs[4]={cpu_to_fdt64(kernel),cpu_to_fdt64(image),cpu_to_fdt64(rd),cpu_to_fdt64(extent)};
    int bytes=32;
    if (kernel+image==rd) {pairs[1]=cpu_to_fdt64(image+extent);bytes=16;}
    const void *reg=fdt_getprop(dt,fdt_path_offset(dt,"/memory"),"reg",&len);
    if (!reg || len!=bytes || CompareMem(reg,pairs,len)) abort();
}
// The two RAM banks span 16 GiB, but case 21 describes only 2 GiB of
// ordinary firmware memory. A gap in the map cannot be given to Linux.
void inspect_native_memory(const VOID *dt,int scenario){
    static const UINT64 split[][2]={
        {0xd8000000ULL,0x8000000},{0x200000000ULL,8192},{0x200005000ULL,4096}};
    int mem=fdt_path_offset(dt,"/memory"),len=0;
    const UINT8 *reg=fdt_getprop(dt,mem,"reg",&len);
    if (!reg || len<=0 || len%16 || len>64*16) abort();
    if (scenario==24 && len!=sizeof split) abort();
    if (scenario==124 && len!=32) abort();
    UINT64 previous=0,total=0;
    for(int i=0;i<len;i+=16){
        UINT64 pair[2];
        CopyMem(pair,reg+i,sizeof pair);
        UINT64 base=fdt64_to_cpu(pair[0]),size=fdt64_to_cpu(pair[1]);
        if(!size || previous>base || base>~0ULL-size || (base|size)&4095) abort();
        if(scenario==24){
            if(base!=split[i/16][0] || size!=split[i/16][1]) abort();
        } else if(scenario==124) {
#ifdef FABL_CURRENT_13
            const UINT64 held_bytes=103350272;
#else
            const UINT64 held_bytes=123273216;
#endif
            if(i ? (base!=0x200001000ULL || size!=4096)
                 : (base!=0xd8000000ULL || size!=held_bytes)) abort();
        } else if(base<0x80000000ULL || base+size>0x100000000ULL){
            fprintf(stderr,"case %d: RAM outside conventional memory at %llx + %llx\n",
                    scenario,(unsigned long long)base,(unsigned long long)size);
            exit(2);
        }
        previous=base+size;
        total+=size;
    }
    int n=fdt_path_offset(dt,"/chosen");
    if(!equal(dt,n,"armada,release-commit",expected_commit,sizeof expected_commit) ||
       !equal(dt,n,"bootargs",disk_arguments,sizeof disk_arguments) ||
       !fdt_getprop(dt,n,"linux,initrd-start",NULL) ||
       !fdt_getprop(dt,n,"linux,initrd-end",NULL)) abort();
    printf("Native private DT case=%d spans=%d bytes=%llu\n",scenario,len/16,(unsigned long long)total);
    if (scenario==21) save("memory-view.dtb",dt,fdt_totalsize(dt));
}
#endif
