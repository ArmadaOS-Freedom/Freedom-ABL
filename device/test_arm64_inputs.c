// SPDX-License-Identifier: GPL-3.0-or-later
#include "firmware.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "boot_options.h"
#include "arm64_inputs.h"

#define CHECK(x) do { if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);exit(1);} } while (0)
EFI_GUID gFdtTableGuid={0xb1b621d5,0xf19c,0x41a5,{0x83,0x0b,0xd9,0x15,0x2c,0x69,0xaa,0xe0}};
static int mode,reads,trees;
char arm64_window_result='P';
char arm64_classic='P',arm64_layout='C',arm64_pages='P';
UINT16 arm64_low_mib=0x111,arm64_high_mib=0x1234;
char arm64_disk_tree(const RamPartitionEntry *ranges,UINT32 n,UINT32 *reserved) {
    CHECK(n==(mode==4 || mode==11 ? 1u : 2u));
    CHECK(ranges[0].Base==0x80000000 && ranges[0].AvailableLength==0x80000000);
    trees++;
    *reserved=24;
    return 'T';
}
static EFI_STATUS EFIAPI banks(EFI_RAMPARTITION_PROTOCOL *p,RamPartitionEntry *out,UINT32 *n) {
    CHECK(p && n);
    reads++;
    if (!out) {
        CHECK(!*n);
        *n=mode==1?65:2;
        return mode==2?EFI_DEVICE_ERROR:EFI_BUFFER_TOO_SMALL;
    }
    CHECK(*n==2);
    out[0]=(RamPartitionEntry){0x80000000,0x80000000};
    out[1]=(RamPartitionEntry){0x100000000ULL,0x380000000ULL};
    if (mode==3) out[1].Base--;
    if (mode==4) out[1].AvailableLength=0;
    if (mode==5) out[1].Base=~0ULL-1;
    if (mode==6) *n=3;
    if (mode==9) out[0].AvailableLength=out[1].AvailableLength=0;
    if (mode==10) {
        RamPartitionEntry tmp=out[1];
        out[1]=out[0];out[0]=tmp;
    }
    if (mode==11) {
        out[0].AvailableLength=0;
        out[1]=(RamPartitionEntry){0x80000000,0x80000000};
    }
    return mode==7?EFI_DEVICE_ERROR:EFI_SUCCESS;
}
static EFI_RAMPARTITION_PROTOCOL provider={
    .Revision=EFI_RAMPARTITION_PROTOCOL_REVISION,.GetRamPartitions=banks
};
static EFI_STATUS EFIAPI find(EFI_GUID *id,VOID *registration,VOID **protocol) {
    CHECK(!registration && protocol && !*protocol);
    if (id->Data1==0x5172ffb5) {
        if (mode==8) return EFI_NOT_FOUND;
        *protocol=&provider;
        return EFI_SUCCESS;
    }
    if (id->Data1==0x6bc66b9a) return EFI_DEVICE_ERROR;
    if (id->Data1==0x1a7c0eb8 || id->Data1==0x8e5eff91) {
        *protocol=(VOID *)1;
        return EFI_SUCCESS;
    }
    CHECK(id->Data1==0xe617d64c || id->Data1==0xdda0d135);
    return EFI_NOT_FOUND;
}

int main(void) {
    EFI_BOOT_SERVICES services={.LocateProtocol=find};
    EFI_SYSTEM_TABLE st={.BootServices=&services};
    EFI_CONFIGURATION_TABLE tables[2]={{.VendorTable=(VOID *)1},{.VendorTable=(VOID *)2}};
    tables[0].VendorGuid=tables[1].VendorGuid=gFdtTableGuid;
    CHECK(!strcmp(arm64_inputs(&st),"v4/--1-?1/R/02/0000000400000000/00/T/18/P/0111/1234/C/P/P"));
    CHECK(reads==2 && trees==1);
    st.ConfigurationTable=tables;
    st.NumberOfTableEntries=1;
    CHECK(arm64_inputs(&st)[3]=='1');
    st.NumberOfTableEntries=2;
    CHECK(arm64_inputs(&st)[3]=='?');
    st.NumberOfTableEntries=1;
    tables[0].VendorTable=NULL;
    CHECK(arm64_inputs(&st)[3]=='?');
    st.ConfigurationTable=NULL;
    CHECK(arm64_inputs(&st)[3]=='?');
    st.NumberOfTableEntries=0;
    for (mode=1;mode<=11;mode++) {
        reads=trees=0;
        const char *answer=arm64_inputs(&st);
        CHECK(answer[10]==" B?ORV??" "-ZRR"[mode]);
        if (mode==4 || mode==11)
            CHECK(!strcmp(answer+11,"/01/0000000080000000/01/T/18/P/0111/1234/C/P/P") && trees==1);
        else if (mode==10)
            CHECK(!strcmp(answer+11,"/02/0000000400000000/00/T/18/P/0111/1234/C/P/P") && trees==1);
        else
            CHECK(!strcmp(answer+11,"/00/0000000000000000/00/-/00/-/0000/0000/-/-/-") && !trees);
        CHECK(reads==(mode==8?0:mode<=2?1:2));
    }
    reads=mode=0;
    provider.Revision=0;
    CHECK(arm64_inputs(&st)[10]=='U' && !reads);
    services.LocateProtocol=NULL;
    CHECK(!strcmp(arm64_inputs(&st),"v4/-?????" "/?/00/0000000000000000/00/-/00/-/0000/0000/-/-/-"));
    puts("ARM64 inputs: 18 firmware cases passed");
}
