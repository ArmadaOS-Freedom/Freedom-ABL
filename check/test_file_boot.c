// SPDX-License-Identifier: GPL-3.0-or-later
// The host uses the #13 file read by the same EXT4 driver from the capture.
#include "Efi/Efi.h"
#include "Base/Memory.h"
#include "Base/Buffer.h"
#include "Core/EfiData.h"
#include <Protocol/DeferredImageLoad.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"file boot line %d: %s\n",__LINE__,#x);exit(2);}} while (0)
static const char *last;
static void trace(const char *s) { last=s; }
static int disk,other,parent,child;
static EFI_BOOT_SERVICES svc;
static EFI_SYSTEM_TABLE system_table;
EFI_BOOT_SERVICES *gBS=&svc;
EFI_HANDLE gImageHandle=&parent;
EFI_SYSTEM_TABLE *gST=&system_table;
EFI_GUID gEfiSimpleFileSystemProtocolGuid=EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
EFI_GUID gEfiDevicePathProtocolGuid=EFI_DEVICE_PATH_PROTOCOL_GUID;
EFI_GUID gEfiLoadedImageProtocolGuid=EFI_LOADED_IMAGE_PROTOCOL_GUID;
static EFI_LOADED_IMAGE_PROTOCOL li;
static EFI_BLOCK_IO_MEDIA media;
static EFI_BLOCK_IO_PROTOCOL io={.Media=&media};
static EFI_SIMPLE_FILE_SYSTEM_PROTOCOL fs;
static UINT8 dp[]={4,1,42,0,[42]=127,255,4,0},remaining[512];
static int calls,unloads;
enum trial { GOOD,NO_FS,BAD_NODE,WRONG_DISK,BAD_REST,REJECT,DENY_CLEAR,DENY_VALUE,VIOLATION,NO_HANDLE,NULL_HANDLE,OTHER_ERROR,
    CHANGED,WRONG_PARENT,WRONG_TYPE,WRONG_VOLUME,WRONG_FILE,TRUNCATED,ALTERED,
    ALTERED_HEADER,WRONG_BASE,REBASED,EXECUTABLE_DIFF,NO_PROTOCOL };
static enum trial mode;
static OABL_BUFFER raw;
static UINT8 *loaded;
static char bls_path[220];
VOID *AllocatePool(UINTN n) {return malloc(n);}
VOID *AllocateZeroArray(UINTN n,UINTN s) {return calloc(n,s);}
VOID *ResizePool(VOID *ptr,UINTN n) {return realloc(ptr,n);}
static UINT8 listed_path[4096] __attribute__((aligned(4096)));
static int book, snapshots, releases;
static EFI_GUID deferred_guid=EFI_DEFERRED_IMAGE_LOAD_PROTOCOL_GUID;
static EFI_HANDLE *returned_handles;
void FreePool(VOID *ptr) {CHECK(!ptr || ptr!=returned_handles);free(ptr);}
static EFI_STATUS EFIAPI release(VOID *p) {
    CHECK(p && p==returned_handles);
    free(p);
    returned_handles=NULL;
    ++releases;
    return EFI_SUCCESS;
}
UINT8 *MemoryMapGet(UINTN *count,UINTN *stride) {
    EFI_MEMORY_DESCRIPTOR *d=calloc(1,sizeof *d);
    CHECK(d);
    d->PhysicalStart=(UINTN)listed_path;
    d->Type=EfiBootServicesData;
    d->NumberOfPages=1;
    *count=1;*stride=sizeof *d;
    return (UINT8 *)d;
}
static EFI_STATUS EFIAPI list_provider(EFI_LOCATE_SEARCH_TYPE type,EFI_GUID *guid,VOID *key,
                                       UINTN *count,EFI_HANDLE **handles) {
    CHECK(type==ByProtocol && !key && !memcmp(guid,&deferred_guid,sizeof *guid));
    CHECK(!returned_handles);
    *count=1;
    *handles=returned_handles=malloc(sizeof(EFI_HANDLE));
    CHECK(returned_handles);
    (*handles)[0]=&book;
    ++snapshots;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI info(EFI_DEFERRED_IMAGE_LOAD_PROTOCOL *self,UINTN i,
        EFI_DEVICE_PATH_PROTOCOL **p,VOID **image,UINTN *bytes,BOOLEAN *policy) {
    CHECK(self && p && image && bytes && policy && !returned_handles);
    if (i || !calls || mode==REJECT) return EFI_NOT_FOUND;
    *p=(EFI_DEVICE_PATH_PROTOCOL *)listed_path;
    *image=NULL;*bytes=0;*policy=FALSE;
    return EFI_SUCCESS;
}
static EFI_DEFERRED_IMAGE_LOAD_PROTOCOL deferred_provider={info};
extern const char *freedom_deferred_report(void);
VOID *GetProtocol(EFI_HANDLE h,EFI_GUID *guid) {
    if (h==&book && !memcmp(guid,&deferred_guid,sizeof *guid)) return &deferred_provider;
    if (h==&disk && guid==&gEfiDevicePathProtocolGuid) return dp;
    if (h==&disk && guid==&gEfiSimpleFileSystemProtocolGuid && mode!=NO_FS) return &fs;
    if (h==&child && guid==&gEfiLoadedImageProtocolGuid && mode!=NO_PROTOCOL) return &li;
    return NULL;
}
static EFI_STATUS EFIAPI locate(EFI_GUID *guid,EFI_DEVICE_PATH_PROTOCOL **p,EFI_HANDLE *h) {
    CHECK(guid==&gEfiSimpleFileSystemProtocolGuid && !memcmp(*p,dp,42));
    *p=(EFI_DEVICE_PATH_PROTOCOL *)((UINT8 *)*p+(mode==BAD_REST ? 44 : 42));
    *h=mode==WRONG_DISK ? &other : &disk;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI load(BOOLEAN boot,EFI_HANDLE source,EFI_DEVICE_PATH_PROTOCOL *path,
                              VOID *buffer,UINTN length,EFI_HANDLE *out) {
    CHECK(!boot && source==&parent && path && !buffer && !length && out);
    CHECK(++calls==1 && !memcmp(path,dp,42));
    UINT8 *file=(UINT8 *)path+42;
    UINTN n=file[2]+256u*file[3];
    CHECK(n>=8 && n+4<=sizeof remaining && file[0]==4 && file[1]==4);
    CHECK(n==4+2*(strlen(bls_path)+1));
    for (size_t i=0; i<=strlen(bls_path); i++)
        CHECK(file[4+2*i]==(UINT8)bls_path[i] && !file[5+2*i]);
    CHECK(!memcmp(file+n,gUefiEndNode,4));
    CHECK(snapshots==1 && releases==1 && !returned_handles);
    memcpy(listed_path,path,42+n+4);
    if (mode==DENY_VALUE) listed_path[40]^=1;
    memcpy(remaining,file,n+4);
    if (mode==REJECT) return EFI_ACCESS_DENIED;
    if (mode==DENY_CLEAR) { *out=NULL; return EFI_ACCESS_DENIED; }
    if (mode==DENY_VALUE) { *out=&other; return EFI_ACCESS_DENIED; }
    if (mode==NULL_HANDLE) { *out=NULL; return EFI_SUCCESS; }
    if (mode==OTHER_ERROR) return EFI_DEVICE_ERROR;
    if (mode==NO_HANDLE) return EFI_SUCCESS;
    *out=&child;
    if (mode==VIOLATION) return EFI_SECURITY_VIOLATION;
    li=(EFI_LOADED_IMAGE_PROTOCOL){.ParentHandle=&parent,.SystemTable=gST,.DeviceHandle=&disk,
       .ImageCodeType=EfiLoaderCode,.ImageBase=loaded,.ImageSize=0x4bd0000,
       .FilePath=(EFI_DEVICE_PATH_PROTOCOL *)remaining};
    if (mode==CHANGED) media.MediaId++;
    if (mode==WRONG_PARENT) li.ParentHandle=&other;
    if (mode==WRONG_TYPE) li.ImageCodeType=EfiBootServicesCode;
    if (mode==WRONG_VOLUME) li.DeviceHandle=&other;
    if (mode==WRONG_FILE) remaining[8]^=1;
    if (mode==TRUNCATED) li.ImageSize=raw.Len-1;
    if (mode==ALTERED) loaded[raw.Len-1]^=1;
    if (mode==EXECUTABLE_DIFF) loaded[0x10000]^=1;
    if (mode==ALTERED_HEADER) loaded[104]^=1;
    if (mode==WRONG_BASE) loaded[112]^=1;
    if (mode==REBASED) { UINT64 base=(UINTN)loaded;memcpy(loaded+112,&base,8); }
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI unload(EFI_HANDLE image) {
    CHECK(image==&child && ++unloads==1);
    return EFI_SUCCESS;
}
#include "file_boot.h"
static int began,ended;
static VOID EFIAPI begin(VOID) {CHECK(!calls && !began++);}
static BOOLEAN EFIAPI end(LoadStats *s) {
    CHECK(began==1 && calls==1 && !ended++);
    s->state='c';
    return TRUE;
}
static void one(enum trial t,EFI_STATUS expected,int expected_calls,int expected_unloads) {
    EFI_HANDLE result=NULL;
    mode=t;
    snapshots=releases=calls=unloads=began=ended=0;
    last=NULL;
    media=(EFI_BLOCK_IO_MEDIA){.MediaPresent=TRUE,.LogicalPartition=TRUE,.MediaId=9};
    dp[2]=t==BAD_NODE ? 0 : 42;
    memcpy(loaded,raw.Data,raw.Len);
    LoadStats stats={0};
    LoadObserver o={begin,end};
    EFI_STATUS rc=boot_checked_path(&disk,&io,9,bls_path,&raw,&result,&o,&stats);
    CHECK(snapshots==calls+(expected==EFI_ACCESS_DENIED) && releases==snapshots);
    if (calls) CHECK(!strcmp(freedom_deferred_report(),t==DENY_CLEAR?"path_added":
               t==DENY_VALUE?"no_match":t==REJECT?"empty":"not_applicable"));
    CHECK(began==calls && ended==calls && (!calls || stats.state=='c'));
    CHECK(rc==expected && calls==expected_calls && unloads==expected_unloads);
    CHECK(result==(expected==EFI_SUCCESS ? &child : NULL));
    if (t==REJECT) CHECK(last && !strcmp(last,"BLS_OUT_UNCHANGED"));
    if (t==DENY_CLEAR) CHECK(last && !strcmp(last,"BLS_OUT_NULL"));
    if (t==DENY_VALUE) CHECK(last && !strcmp(last,"BLS_OUT_UNEXPECTED"));
    if (t==VIOLATION || t==OTHER_ERROR) CHECK(last && !strcmp(last,"BLS_LOAD"));
}
int main(void) {
    svc.LocateHandleBuffer=list_provider;svc.FreePool=release;
    svc.LoadImage=load;svc.LocateDevicePath=locate;svc.UnloadImage=unload;
    FILE *conf=fopen("/tmp/profile13/bls","rb");
    char line[1024];
    CHECK(conf);
    while (fgets(line,sizeof line,conf)) {
        if (strncmp(line,"linux ",6)) continue;
        size_t n=strcspn(line+6,"\r\n");
        CHECK(!bls_path[0] && n<sizeof bls_path);
        for (size_t i=0;i<n;i++) bls_path[i]=line[6+i]=='/' ? '\\' : line[6+i];
    }
    CHECK(!fclose(conf) && !strncmp(bls_path,"\\boot\\ostree\\",13));
    FILE *fp=fopen("/tmp/profile13/kernel","rb");
    raw.Len=raw.Cap=78612992;
    raw.Data=malloc(raw.Len);
    loaded=aligned_alloc(65536,0x4bd0000);
    CHECK(fp && raw.Data && loaded && fread(raw.Data,1,raw.Len,fp)==raw.Len);
    CHECK(fgetc(fp)==EOF && !fclose(fp));
    one(GOOD,EFI_SUCCESS,1,0);
    one(REBASED,EFI_SUCCESS,1,0);
    for (int i=NO_FS;i<=BAD_REST;i++) one(i,EFI_NO_MEDIA,0,0);
    one(REJECT,EFI_ACCESS_DENIED,1,0);
    one(DENY_CLEAR,EFI_ACCESS_DENIED,1,0);
    one(DENY_VALUE,EFI_ACCESS_DENIED,1,0);
    one(NULL_HANDLE,EFI_PROTOCOL_ERROR,1,0);
    one(OTHER_ERROR,EFI_DEVICE_ERROR,1,0);
    one(VIOLATION,EFI_SECURITY_VIOLATION,1,1);
    one(NO_HANDLE,EFI_PROTOCOL_ERROR,1,0);
    one(CHANGED,EFI_MEDIA_CHANGED,1,1);
    for (int i=WRONG_PARENT;i<=NO_PROTOCOL;i++) if(i!=REBASED) one(i,EFI_COMPROMISED_DATA,1,1);
    free(loaded);free(raw.Data);
    puts("PASS 24 cases: exact BLS file, single decision, OUT null/unchanged/unexpected, deferred paths and ownership, child checks and cleanup");
}
