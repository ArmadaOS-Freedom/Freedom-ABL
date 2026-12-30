// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Pi/PiStatusCode.h>
#include <Protocol/ReportStatusCodeHandler.h>
#include "load_stats.h"

// EDK II StatusCodeDataTypeDebug. Only examine the inline format literal.
// Arguments can contain pointers. Never dereference or transmit them.
#define FABL_DEBUG_GUID {0x9a4e9246,0xd553,0x11d5,{0x87,0xe2,0,0x06,0x29,0x45,0xc3,0xb9}}
static volatile LoadStats sample;
static volatile BOOLEAN sampling;
static EFI_RSC_HANDLER_PROTOCOL *registered;
static EFI_DISK_IO_PROTOCOL *source_disk;

static UINT16 categories(const EFI_STATUS_CODE_DATA *data) {
    static const EFI_GUID debug_type=FABL_DEBUG_GUID;
    static const char *const names[]={"pe/coff","signature","authentication","policy",
        "denied","resource","allocat","relocat","unsupported","loadimage","invalid image","malformed"};
    // 4 bytes of debug level plus 12 UINT64 arguments precede the format.
    if (!data || ((UINTN)data & 3) || data->HeaderSize!=sizeof(*data) ||
        data->Size<=100 || data->Size>200 || CompareMem(&data->Type,&debug_type,16)) return 0;
    const UINT8 *fmt=(const UINT8 *)(data+1)+100;
    UINTN length=0,bound=data->Size-100;
    while (length<bound && fmt[length]) length++;
    if (length==bound) return 0;
    UINT16 flags=0;
    for (UINTN k=0;k<sizeof names/sizeof *names;k++) {
        for (UINTN i=0;i<length;i++) {
            UINTN j=0;
            while (i+j<length && names[k][j]) {
                UINT8 c=fmt[i+j];
                if (c>='A' && c<='Z') c+='a'-'A';
                if (c!=(UINT8)names[k][j]) break;
                j++;
            }
            if (!names[k][j]) {flags|=(UINT16)(1u<<k);break;}
        }
    }
    return flags;
}

// No allocation, boot services, output or nested status reports at high TPL.
static EFI_STATUS EFIAPI observe_code(EFI_STATUS_CODE_TYPE type,EFI_STATUS_CODE_VALUE value,
                                      UINT32 instance,EFI_GUID *caller,EFI_STATUS_CODE_DATA *data) {
    (void)instance;(void)caller;
    if (!sampling) return EFI_SUCCESS;
    if (sample.reports!=0xffff) sample.reports++;
    if ((type & EFI_STATUS_CODE_TYPE_MASK)==EFI_ERROR_CODE) {
        if (!sample.errors) sample.first=value;
        if (sample.errors!=0xffff) sample.errors++;
        sample.last=value;
    }
    if ((type & EFI_STATUS_CODE_TYPE_MASK)==EFI_DEBUG_CODE) {
        if (sample.debug!=0xffff) sample.debug++;
        sample.labels|=categories(data);
    }
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI observe_read(EFI_DISK_IO_PROTOCOL *self,UINT32 id,UINT64 pos,UINTN n,VOID *to) {
    (void)self;
    EFI_STATUS rc=source_disk->ReadDisk(source_disk,id,pos,n,to);
    if (sampling && rc==EFI_SUCCESS) {
        sample.bytes=n>0xffffffffu-sample.bytes ? 0xffffffffu : sample.bytes+(UINT32)n;
        if (sample.reads!=0xffff) sample.reads++;
    }
    return rc;
}

// This is the private disk reader used by our EXT4 library. The firmware's
// published DiskIo interface and controller are never changed.
static EFI_DISK_IO_PROTOCOL *counting_disk(EFI_DISK_IO_PROTOCOL *io) {
    static EFI_DISK_IO_PROTOCOL reader;
    source_disk=io;
    reader.Revision=io->Revision;
    reader.ReadDisk=observe_read;
    return &reader;
}

static VOID EFIAPI observe_begin(VOID) {
    EFI_GUID guid=EFI_RSC_HANDLER_PROTOCOL_GUID;
    EFI_RSC_HANDLER_PROTOCOL *p=NULL;
    if (registered || sampling) return;
    sample=(LoadStats){.state='n'};
    if (gBS->LocateProtocol(&guid,NULL,(VOID **)&p)==EFI_SUCCESS && p &&
        p->Register && p->Unregister) {
        EFI_STATUS rc=p->Register(observe_code,TPL_HIGH_LEVEL);
        sample.state=rc==EFI_SUCCESS ? 'c' : 'r';
        if (rc==EFI_SUCCESS || rc==EFI_ALREADY_STARTED) registered=p;
    }
    sampling=TRUE;
}

static BOOLEAN EFIAPI observe_end(LoadStats *out) {
    sampling=FALSE;
    if (registered) {
        EFI_STATUS rc=registered->Unregister(observe_code);
        if (rc==EFI_SUCCESS || rc==EFI_NOT_FOUND) registered=NULL;
        else sample.state='u';
    }
    if (out) *out=sample;
    return !registered;
}
