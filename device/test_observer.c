// SPDX-License-Identifier: GPL-3.0-or-later
#include "Efi/Efi.h"
#include "Base/Memory.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "load_observer.h"
#define CHECK(c) do {if (!(c)) {fprintf(stderr,"observer line %d: %s\n",__LINE__,#c);exit(1);}} while (0)
static EFI_BOOT_SERVICES bs;
EFI_BOOT_SERVICES *gBS=&bs;
static EFI_RSC_HANDLER_CALLBACK handler;
static EFI_STATUS add_rc,del_rc,find_rc;
static EFI_STATUS EFIAPI add(EFI_RSC_HANDLER_CALLBACK cb,EFI_TPL tpl) {
    CHECK(cb && !handler && tpl==TPL_HIGH_LEVEL);
    if (!add_rc) handler=cb;
    return add_rc;
}
static EFI_STATUS EFIAPI del(EFI_RSC_HANDLER_CALLBACK cb) {
    CHECK(cb && handler==cb);
    if (!del_rc || del_rc==EFI_NOT_FOUND) handler=NULL;
    return del_rc;
}
static EFI_RSC_HANDLER_PROTOCOL router={add,del};
static EFI_STATUS EFIAPI locate(EFI_GUID *guid,VOID *registration,VOID **obj) {
    EFI_GUID want=EFI_RSC_HANDLER_PROTOCOL_GUID;
    CHECK(!registration && !memcmp(guid,&want,sizeof want));
    if (!find_rc) *obj=&router;
    return find_rc;
}
static int reads;
static EFI_DISK_IO_PROTOCOL source;
static EFI_STATUS EFIAPI read_source(EFI_DISK_IO_PROTOCOL *disk,UINT32 id,UINT64 offset,UINTN n,VOID *dst) {
    CHECK(disk==&source && id==7 && offset==4096 && n==16 && dst);
    memset(dst,7,n);
    return ++reads==2 ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}
int main(void) {
    UINT8 data[16]={0};
    bs.LocateProtocol=locate;
    source.ReadDisk=read_source;
    EFI_DISK_IO_PROTOCOL *io=counting_disk(&source);
    CHECK(!io->WriteDisk && io->ReadDisk(io,7,4096,16,data)==EFI_SUCCESS && data[15]==7);
    LoadStats stats={0};
    observe_begin();
    CHECK(handler);
    CHECK(io->ReadDisk(io,7,4096,16,data)==EFI_DEVICE_ERROR);
    CHECK(io->ReadDisk(io,7,4096,16,data)==EFI_SUCCESS);
    CHECK(handler(EFI_PROGRESS_CODE,1,1,NULL,NULL)==EFI_SUCCESS);
    CHECK(handler(EFI_ERROR_CODE|EFI_ERROR_MAJOR,0x03040001,1,NULL,NULL)==EFI_SUCCESS);
    CHECK(handler(EFI_ERROR_CODE,0x03050005,2,NULL,NULL)==EFI_SUCCESS);
    struct { EFI_STATUS_CODE_DATA hdr; UINT8 bytes[160]; } msg={.hdr={.HeaderSize=20,.Size=160,.Type=FABL_DEBUG_GUID}};
    memcpy(msg.bytes+100,"PE/COFF: invalid format %p",27);
    CHECK(!handler(EFI_DEBUG_CODE,0,0,NULL,&msg.hdr));
    msg.hdr.Size=99;
    memcpy(msg.bytes+100,"signature",9);
    CHECK(!handler(EFI_DEBUG_CODE,0,0,NULL,&msg.hdr));
    CHECK(observe_end(&stats) && !handler);
    CHECK(stats.state=='c' && stats.bytes==16 && stats.reads==1 && stats.errors==2 &&
          stats.first==0x03040001 && stats.last==0x03050005 && stats.reports==5 &&
          stats.debug==2 && stats.labels==1);
    char result[60];
    describe_load(&stats,result);
    CHECK(!strcmp(result,"v1/c/00000010/0001/0005/0002/03040001/03050005/0002/0001"));
    find_rc=EFI_NOT_FOUND;
    observe_begin();
    CHECK(observe_end(&stats) && !handler && stats.state=='n' && !stats.bytes && !stats.reports);
    find_rc=0;add_rc=EFI_OUT_OF_RESOURCES;
    observe_begin();
    CHECK(observe_end(&stats) && !handler && stats.state=='r');
    add_rc=0;del_rc=EFI_DEVICE_ERROR;
    observe_begin();
    CHECK(handler && !observe_end(&stats) && handler && stats.state=='u');
    CHECK(!handler(EFI_ERROR_CODE,42,1,NULL,NULL));
    del_rc=EFI_NOT_FOUND;
    CHECK(observe_end(&stats) && !handler && !stats.errors);
    puts("PASS PI register/unregister, bounded labels, first and last errors, disk counts, inactive and failed subscription");
}
