// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Protocol/EFIRamPartition.h>

extern EFI_GUID gFdtTableGuid;
char arm64_disk_tree(const RamPartitionEntry *,UINT32,UINT32 *);
extern char arm64_window_result;
extern char arm64_classic,arm64_layout,arm64_pages;
extern UINT16 arm64_low_mib,arm64_high_mib;

// Report the table's presence without following a firmware-owned pointer.
static char arm64_fdt_table(EFI_SYSTEM_TABLE *st) {
    if (st->NumberOfTableEntries>4096 ||
        (st->NumberOfTableEntries && !st->ConfigurationTable)) return '?';
    char found='-';
    for (UINTN i=0;i<st->NumberOfTableEntries;i++) {
        EFI_CONFIGURATION_TABLE *entry=&st->ConfigurationTable[i];
        const UINT8 *a=(const UINT8 *)&entry->VendorGuid,*b=(const UINT8 *)&gFdtTableGuid;
        UINTN j=0;
        while (j<sizeof(EFI_GUID) && a[j]==b[j]) j++;
        if (j!=sizeof(EFI_GUID)) continue;
        if (found!='-' || !entry->VendorTable) return '?';
        found='1';
    }
    return found;
}

static char arm64_ram(EFI_BOOT_SERVICES *bs,RamPartitionEntry banks[64],
                      UINT32 *count,UINT64 *bytes,UINT32 *empty) {
    static EFI_GUID id=EFI_RAMPARTITION_PROTOCOL_GUID;
    if (!bs || !bs->LocateProtocol) return '?';
    VOID *provider=NULL;
    EFI_STATUS rc=bs->LocateProtocol(&id,NULL,&provider);
    if (rc==EFI_NOT_FOUND) return '-';
    if (rc!=EFI_SUCCESS || !provider) return '?';
    EFI_RAMPARTITION_PROTOCOL *p=provider;
    if (p->Revision!=EFI_RAMPARTITION_PROTOCOL_REVISION || !p->GetRamPartitions) return 'U';
    UINT32 n=0;
    if (p->GetRamPartitions(p,NULL,&n)!=EFI_BUFFER_TOO_SMALL) return '?';
    if (!n || n>64) return 'B';
    UINT32 actual=n;
    if (p->GetRamPartitions(p,banks,&actual)!=EFI_SUCCESS || actual!=n) return '?';
    UINT64 total=0;
    UINT32 used=0;
    for (UINT32 i=0;i<n;i++) {
        UINT64 base=banks[i].Base,len=banks[i].AvailableLength;
        // kShimC dt/handoff.c drops zero-length placeholders.
        if (!len) continue;
        if (base>~(UINT64)0-len || total>~(UINT64)0-len) return 'V';
        UINT32 j=used;
        while (j && banks[j-1].Base>base) {
            banks[j]=banks[j-1];
            j--;
        }
        if ((j && banks[j-1].Base+banks[j-1].AvailableLength>base) ||
            (j<used && base+len>banks[j+1].Base)) return 'O';
        banks[j]=(RamPartitionEntry){base,len};
        used++;
        total+=len;
    }
    if (!used) return 'Z';
    *bytes=total;
    *count=used;
    *empty=n-used;
    return 'R';
}

// Only the RAM provider is queried. Don't start a verification transaction.
static const char *arm64_inputs(EFI_SYSTEM_TABLE *st) {
    static EFI_GUID ids[]={
        {0xe617d64c,0xfe08,0x46da,{0xf4,0xdc,0xbb,0xd5,0x87,0x0c,0x73,0x00}}, // DT fixup
        {0x1a7c0eb8,0x5646,0x45f7,{0xab,0x20,0xea,0xe5,0xda,0x46,0x40,0xa2}}, // DDR
        {0xdda0d135,0xaa5b,0x42ff,{0x85,0xac,0xe3,0xad,0x6e,0xfb,0x46,0x19}}, // GBL OS
        {0x6bc66b9a,0xd5c9,0x4c02,{0x9d,0xa9,0x50,0xaf,0x19,0x8d,0x91,0x2c}}, // GBL AVB
        {0x8e5eff91,0x21b6,0x47d3,{0xaf,0x2b,0xc1,0x5a,0x01,0xe0,0x20,0xec}} // Qcom VB
    };
    static const char hex[]="0123456789abcdef";
    static char result[]="v4/------/-/00/0000000000000000/00/-/00/-/0000/0000/-/-/-";
    result[3]=arm64_fdt_table(st);
    for (UINTN i=0;i<sizeof(ids)/sizeof(ids[0]);i++)
        result[i+4]=option_provider(st->BootServices,&ids[i]);
    RamPartitionEntry banks[64];
    UINT32 n=0,empty=0,reserved=0;
    UINT64 bytes=0;
    result[10]=arm64_ram(st->BootServices,banks,&n,&bytes,&empty);
    result[12]=hex[n>>4];
    result[13]=hex[n&15];
    for (UINTN i=0;i<16;i++) result[30-i]=hex[(bytes>>(4*i))&15];
    result[32]=hex[empty>>4];
    result[33]=hex[empty&15];
    result[35]=result[10]=='R' ? arm64_disk_tree(banks,n,&reserved) : '-';
    result[37]=hex[reserved>>4];
    result[38]=hex[reserved&15];
    result[40]=result[35]=='T' ? arm64_window_result : '-';
    for (UINTN i=0;i<4;i++) {
        result[45-i]=hex[result[35]=='T' ? (arm64_low_mib>>(4*i))&15 : 0];
        result[50-i]=hex[result[35]=='T' ? (arm64_high_mib>>(4*i))&15 : 0];
    }
    result[52]=result[35]=='T' ? arm64_layout : '-';
    result[54]=result[35]=='T' ? arm64_pages : '-';
    result[56]=result[35]=='T' ? arm64_classic : '-';
    return result;
}
