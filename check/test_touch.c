// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <libfdt.h>
#include "touch_fixup.h"

static unsigned char init[4096]="ANDROID!",vendor[4096]="VNDRBOOT";
static _Alignas(8) unsigned char dt[8192],before[8192];
static AndroidWindow w;
static int spi, nvt;
static void put(unsigned char *p,unsigned value) {
    for(int i=0;i<4;i++)p[i]=(unsigned char)(value>>(8*i));
}
static void fixture(void) {
    memset(dt,0,sizeof dt);
    assert(!fdt_create_empty_tree(dt,sizeof dt));
    int chosen=fdt_add_subnode(dt,0,"chosen");
    assert(!fdt_setprop_u64(dt,chosen,"linux,initrd-start",w.initrd));
    assert(!fdt_setprop_u64(dt,chosen,"linux,initrd-end",w.end-123));
    int soc=fdt_add_subnode(dt,0,"soc");
    int qup=fdt_add_subnode(dt,soc,"qcom,qupv3_4_geni_se@1ac0000");
    spi=fdt_add_subnode(dt,qup,"spi@1a80000");
    assert(!fdt_setprop_u32(dt,spi,"spi-max-frequency",19200000));
    nvt=fdt_add_subnode(dt,spi,"novatek@0");
    assert(!fdt_setprop_string(dt,nvt,"compatible","novatek,NVT-ts-spi"));
    assert(!fdt_setprop_u32(dt,nvt,"reg",0));
    assert(!fdt_setprop_u32(dt,nvt,"spi-max-frequency",9600000));
}
static void reject(void) {
    memcpy(before,dt,sizeof dt);
    assert(touch_apply(dt,sizeof dt,&w)==-1 && !memcmp(before,dt,sizeof dt));
}
int main(void) {
    put(init+40,4);put(init+12,3000000);put(vendor+8,4);
    put(vendor+12,4096);put(vendor+24,45000001);
    assert(touch_window(0x90000000,0x10000000,init,vendor,&w)==1);
    assert(w.end==0xa0000000 && w.tree+TB_DT_WINDOW+4096==w.initrd);
    assert(w.initrd==w.end-((3000000+4095)/4096+(45000001+4095)/4096+1)*4096);
    assert(!touch_window(0x90000001,0x10000000,init,vendor,&w));
    assert(!touch_window(0x90000000,0x4000000,init,vendor,&w));
    assert(!touch_window(0xffffffff80000000ULL,0x10000000,init,vendor,&w));
    put(vendor+12,8192);assert(!touch_window(0x90000000,0x10000000,init,vendor,&w));put(vendor+12,4096);
    put(init+40,3);assert(!touch_window(0x90000000,0x10000000,init,vendor,&w));put(init+40,4);
    fixture();
    memcpy(before,dt,sizeof dt);
    assert(touch_apply(dt,sizeof dt,&w)==1);
    assert(!fdt_setprop_inplace_u32(before,spi,"spi-max-frequency",4800000));
    assert(!memcmp(dt,before,sizeof dt));
    assert(touch_apply(dt,sizeof dt,&w)==0 && !memcmp(dt,before,sizeof dt));
    fixture();assert(!fdt_setprop_string(dt,nvt,"compatible","unrelated"));reject();
    fixture();assert(!fdt_setprop_string(dt,nvt,"status","disabled"));reject();
    fixture();assert(!fdt_setprop_string(dt,spi,"status","disabled"));reject();
    fixture();assert(!fdt_setprop_u32(dt,nvt,"reg",1));reject();
    fixture();assert(!fdt_setprop_u32(dt,spi,"spi-max-frequency",24000000));reject();
    fixture();w.initrd++;reject();w.initrd--;
    fixture();assert(!fdt_del_node(dt,nvt));reject();
    fixture();dt[0]=0;reject();
    fixture();assert(touch_apply(dt,sizeof dt-1,&w)==-1);
    puts("TB323FU touch: matched FDT 19.2 -> 4.8 MHz, idempotence, address and negative controls OK");
}
