// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "image_report.h"

static const char *execution="not_applicable";

const char *freedom_execution_report(void) {
    return execution;
}

// A vendor table lacks a byte count. Confine all reads to its data descriptor
// and the parser's independent cap. Never dereference an MMIO or RP address.
static ExecTable exec_table(void) {
    EFI_GUID db={0xd719b2cb,0x3d3a,0x4596,{0xa3,0xbc,0xda,0xd0,0x0e,0x67,0x65,0x6f}};
    ExecTable t={0};
    UINTN addr=0;
    for (UINTN i=0;i<gST->NumberOfTableEntries;i++) {
        EFI_CONFIGURATION_TABLE *entry=&gST->ConfigurationTable[i];
        if (!CompareGuid(&entry->VendorGuid,&db)) continue;
        if (t.present) return t;
        t.present=TRUE;
        addr=(UINTN)entry->VendorTable;
    }
    if (!addr) return t;
    UINTN count,stride;
    UINT8 *map=MemoryMapGet(&count,&stride);
    if (!map) return t;
    for (UINTN i=0;i<count;i++) {
        const EFI_MEMORY_DESCRIPTOR *m=MEMORY_MAP_AT(map,stride,i);
        if (m->Type!=EfiBootServicesData && m->Type!=EfiRuntimeServicesData &&
            m->Type!=EfiLoaderData && m->Type!=EfiACPIReclaimMemory) continue;
        if (m->Attribute & EFI_MEMORY_RP || addr<m->PhysicalStart ||
            m->NumberOfPages>(~(UINT64)0-m->PhysicalStart)/4096u) continue;
        UINT64 limit=m->PhysicalStart+m->NumberOfPages*4096u;
        if (addr>=limit) continue;
        t.bytes=(const UINT8 *)addr;
        t.size=limit-addr;
        break;
    }
    FreePool(map);
    return t;
}

static void exec_report(int before,EFI_HANDLE disk,const char *path) {
    ExecTable t=exec_table();
    if (!t.present || before<0 || exec_count(t)<=before) {
        execution=exec_compare(before,t,NULL,0);
        return;
    }
    // Reconstruct the same internal path passed to LoadImage, but only
    // after LoadImage returned. Do not change the loader or retry the image.
    OABL_BUFFER node={0},full={0};
    const UINT8 *dp=GetProtocol(disk,&gEfiDevicePathProtocolGuid);
    UINTN len=0;
    while (dp && len<=4092) {
        UINTN n=dp[len+2]+256u*dp[len+3];
        if (n<4 || n>4096-len) break;
        if (dp[len]==END_DEVICE_PATH_TYPE) {
            if (dp[len+1]==END_ENTIRE_DEVICE_PATH_SUBTYPE && n==4 &&
                UefiFilePathNode(path,&node))
                UefiJoin((OABL_BYTES[]){{dp,len+n},BufferBytes(&node)},2,&full);
            break;
        }
        len+=n;
    }
    execution=exec_compare(before,t,full.Data,full.Len);
    BufferFree(&full);
    BufferFree(&node);
}
