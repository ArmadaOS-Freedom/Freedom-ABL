// SPDX-License-Identifier: GPL-3.0-or-later
// Paired observations around the ordinary LoadImage call, with no real loader.
#include "firmware.h"
#include <Protocol/DeferredImageLoad.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);exit(1);} } while (0)
static int disk,parent,child,other,book,reads,loads,queries;
static EFI_BOOT_SERVICES svc;
EFI_BOOT_SERVICES *gBS=&svc;
EFI_HANDLE gImageHandle=&parent;
EFI_GUID gEfiDevicePathProtocolGuid=EFI_DEVICE_PATH_PROTOCOL_GUID;
static EFI_GUID deferred_guid=EFI_DEFERRED_IMAGE_LOAD_PROTOCOL_GUID;
static UINT8 device[]={4,1,42,0,[42]=127,255,4,0};
static UINT8 kernel[]={0x4d,0x5a,0,1};
static const char path[]="\\ostree\\test-kernel";
static UINT8 record[8192] __attribute__((aligned(4096)));
static UINT8 unowned[]={1,2,3};
static UINTN size;
static VOID *firmware_handles;
static int handles_allocated, handles_freed;
static EFI_STATUS request;
static enum {NEW,WITH_IMAGE,NONE,OLD,DIFFERENT,OPTION,ERROR_ROW,MALFORMED,
             TWO,ABSENT,CHANGED,FULL,TRUNCATED,DISAPPEAR,UNREADABLE,SKIP,
             DUPLICATE,SHORT_PATH,LATE,FAIL_MAP,UNRELATED_PREVIOUS} mode;
extern const char *freedom_deferred_report(void);
VOID *AllocatePool(UINTN n) {return malloc(n);}
VOID *AllocateZeroArray(UINTN n,UINTN s) {return calloc(n,s);}
VOID *ResizePool(VOID *p,UINTN n) {return realloc(p,n);}
// Firmware-owned arrays have no OpenABL allocator header. Keep the domains
// separate even when both are backed by malloc in this host test.
void FreePool(VOID *p) {CHECK(!p || p!=firmware_handles);free(p);}
static EFI_STATUS EFIAPI release_handles(VOID *p) {
    CHECK(p && p==firmware_handles);
    firmware_handles=NULL;
    handles_freed++;
    free(p);
    return EFI_SUCCESS;
}
UINT8 *MemoryMapGet(UINTN *n,UINTN *stride) {
    if (mode==FAIL_MAP) return NULL;
    EFI_MEMORY_DESCRIPTOR *d=calloc(1,sizeof *d);
    *n=1;*stride=sizeof *d;
    d->Type=EfiBootServicesData;d->NumberOfPages=2;
    d->PhysicalStart=(UINTN)record;
    if (mode==UNREADABLE) d->Attribute=EFI_MEMORY_RP;
    return (UINT8 *)d;
}
static EFI_STATUS EFIAPI locate(EFI_LOCATE_SEARCH_TYPE type,EFI_GUID *g,VOID *search,
                                 UINTN *n,EFI_HANDLE **handles) {
    CHECK(type==ByProtocol && !memcmp(g,&deferred_guid,sizeof *g) && search==NULL);
    queries++;
    if (mode==ABSENT || (mode==DISAPPEAR && loads) || (mode==LATE && !loads)) return EFI_NOT_FOUND;
    *n=mode==TWO ? 2 : 1;
    *handles=malloc(*n*sizeof **handles);
    CHECK(*handles && !firmware_handles);
    firmware_handles=*handles;
    handles_allocated++;
    (*handles)[0]=mode==CHANGED && loads ? &other : &book;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI get(EFI_DEFERRED_IMAGE_LOAD_PROTOCOL *self,UINTN i,
                  EFI_DEVICE_PATH_PROTOCOL **dp,VOID **image,UINTN *bytes,BOOLEAN *boot) {
    CHECK(self && dp && image && bytes && boot && ++reads<=66);
    if (mode==ERROR_ROW) return EFI_DEVICE_ERROR;
    if (mode==NONE || (i>0 && mode!=DUPLICATE && mode!=FULL && mode!=UNRELATED_PREVIOUS) ||
        (!loads && mode!=OLD && mode!=UNRELATED_PREVIOUS) ||
        (mode==UNRELATED_PREVIOUS && i>=(loads?2u:1u)) || (mode==DUPLICATE && i>=2)) return EFI_NOT_FOUND;
    *boot=mode==OPTION;
    *image=mode==WITH_IMAGE ? (VOID *)unowned : NULL;
    *bytes=*image ? sizeof unowned : 0;
    UINT8 *p=record+1024;
    memcpy(p,record,size);
    if (mode==MALFORMED) p[2]=0;
    if (mode==DIFFERENT || (mode==UNRELATED_PREVIOUS && !i)) p[40]^=1;
    if (mode==SHORT_PATH) memcpy(p,device,sizeof device);
    if (mode==TRUNCATED) p=record+sizeof record-1;
    *dp=(EFI_DEVICE_PATH_PROTOCOL *)p;
    return EFI_SUCCESS;
}
static EFI_DEFERRED_IMAGE_LOAD_PROTOCOL provider={get};
VOID *GetProtocol(EFI_HANDLE h,EFI_GUID *g) {
    if (h==&disk && g==&gEfiDevicePathProtocolGuid) return device;
    CHECK(!memcmp(g,&deferred_guid,sizeof *g) && (h==&book||h==&other));
    return &provider;
}
static EFI_STATUS EFIAPI load(BOOLEAN policy,EFI_HANDLE src,EFI_DEVICE_PATH_PROTOCOL *dev,
                             VOID *buf,UINTN n,EFI_HANDLE *out) {
    CHECK(++loads==1 && !policy && src==&parent && buf==kernel && n==sizeof kernel);
    CHECK(size && !memcmp(dev,record,size));
    *out=request==EFI_SUCCESS?&child:NULL;
    return request;
}
static int cases;
static void one(int scenario,const char *label) {
    mode=scenario;
    queries=loads=reads=0;
    request=mode==SKIP?EFI_SUCCESS:EFI_ACCESS_DENIED;
    OABL_BUFFER bytes={.Data=kernel,.Len=sizeof kernel,.Cap=sizeof kernel};
    const char *stage=NULL;
    EFI_HANDLE image=NULL;
    EFI_STATUS rc=load_verified_report(&disk,path,&bytes,&image,&stage);
    CHECK(rc==request && loads==1 && queries==(mode==SKIP?1:2));
    CHECK(!firmware_handles && handles_allocated==handles_freed);
    CHECK(image==(request==EFI_SUCCESS?&child:NULL));
    CHECK(stage && !strcmp(stage,mode==SKIP?"LOAD_IMAGE":"LOAD_OUT_NULL"));
    const char *result=freedom_deferred_report();
    if (strcmp(result,label)) fprintf(stderr,"mode=%d %s expected %s\n",scenario,result,label);
    CHECK(!strcmp(result,label));
    CHECK(unowned[0]==1 && unowned[1]==2 && unowned[2]==3);
    cases++;
}
int main(void) {
    svc.LoadImage=load;svc.LocateHandleBuffer=locate;svc.FreePool=release_handles;
    OABL_BUFFER node={0},full={0};
    CHECK(UefiFilePathNode(path,&node));
    CHECK(UefiJoin((OABL_BYTES[]){{device,sizeof device},BufferBytes(&node)},2,&full));
    CHECK(full.Len<1024);size=full.Len;
    memcpy(record,full.Data,size);BufferFree(&full);BufferFree(&node);
    one(NEW,"path_added");one(WITH_IMAGE,"image_added");one(SKIP,"not_applicable");
    one(NONE,"empty");one(ABSENT,"absent");one(OLD,"preexisting");
    one(DIFFERENT,"no_match");one(OPTION,"other_policy");one(ERROR_ROW,"read_error");
    one(MALFORMED,"invalid");one(TWO,"ambiguous");one(CHANGED,"changed");
    one(FULL,"limit");one(TRUNCATED,"invalid");one(DISAPPEAR,"changed");
    one(UNREADABLE,"invalid");one(DUPLICATE,"ambiguous");one(SHORT_PATH,"no_match");
    one(LATE,"changed");one(FAIL_MAP,"invalid");one(UNRELATED_PREVIOUS,"path_added");
    CHECK(handles_allocated>0);
    printf("Firmware handle arrays %d, exact releases %d\n",handles_allocated,handles_freed);
    printf("PASS %d deferred image observations; one unchanged LoadImage per case, no image execution\n",cases);
    return 0;
}
