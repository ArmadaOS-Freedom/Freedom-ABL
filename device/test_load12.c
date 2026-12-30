// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the same path builder as the recovery entry. No image is executed.
#include "firmware.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);exit(1);} } while (0)
static int disk, parent, child, stray, calls, unloads;
static EFI_BOOT_SERVICES svc;
EFI_BOOT_SERVICES *gBS=&svc;
EFI_HANDLE gImageHandle=&parent;
EFI_GUID gEfiDevicePathProtocolGuid=EFI_DEVICE_PATH_PROTOCOL_GUID;
static UINT8 dp[]={4,1,42,0,[42]=127,255,4,0};
static UINT8 data[]={0x4d,0x5a,0x00,0x01};
static const char path[]="\\boot\\ostree\\default-test\\vmlinuz";
static EFI_STATUS status;
enum mode {UNCHANGED, CLEARED, HANDLE, OTHER};
static enum mode result;
VOID *AllocatePool(UINTN n) {return malloc(n);}
VOID *AllocateZeroArray(UINTN n,UINTN s) {return calloc(n,s);}
VOID *ResizePool(VOID *p,UINTN n) {return realloc(p,n);}
void FreePool(VOID *p) {free(p);}
VOID *GetProtocol(EFI_HANDLE h,EFI_GUID *g) {
    return h==&disk && g==&gEfiDevicePathProtocolGuid ? dp : NULL;
}
static EFI_STATUS EFIAPI load(BOOLEAN policy,EFI_HANDLE src,EFI_DEVICE_PATH_PROTOCOL *dev,
                              VOID *buf,UINTN n,EFI_HANDLE *out) {
    CHECK(++calls==1 && !policy && src==&parent && buf==data && n==sizeof data);
    CHECK(dev && !memcmp(dev,dp,42));
    UINT8 *file=(UINT8 *)dev+42;
    CHECK(file[0]==4 && file[1]==4 && file[2]+256*file[3]==4+2*sizeof path);
    for (size_t i=0;i<sizeof path;i++) CHECK(file[4+2*i]==(UINT8)path[i] && !file[5+2*i]);
    CHECK(!memcmp(file+4+2*sizeof path,gUefiEndNode,4));
    if (result==CLEARED) *out=NULL;
    if (result==HANDLE) *out=&child;
    if (result==OTHER) *out=&stray;
    return status;
}
static EFI_STATUS EFIAPI drop(EFI_HANDLE h) {
    CHECK(h==&child && ++unloads==1 && status==EFI_SECURITY_VIOLATION);
    return EFI_SUCCESS;
}
static void one(EFI_STATUS firmware,enum mode output,EFI_STATUS expected,const char *label) {
    calls=unloads=0;status=firmware;result=output;
    EFI_HANDLE image=&stray;
    OABL_BUFFER bytes={.Data=data,.Len=sizeof data,.Cap=sizeof data};
    const char *stage=NULL;
    EFI_STATUS rc=load_verified_report(&disk,path,&bytes,&image,&stage);
    CHECK(rc==expected && calls==1);
    CHECK(image==(expected==EFI_SUCCESS ? &child : NULL));
    CHECK(stage && !strcmp(stage,label));
    CHECK(unloads==(firmware==EFI_SECURITY_VIOLATION && result==HANDLE));
}
int main(void) {
    svc.LoadImage=load;svc.UnloadImage=drop;
    one(EFI_ACCESS_DENIED,UNCHANGED,EFI_ACCESS_DENIED,"LOAD_OUT_UNCHANGED");
    one(EFI_ACCESS_DENIED,CLEARED,EFI_ACCESS_DENIED,"LOAD_OUT_NULL");
    one(EFI_ACCESS_DENIED,OTHER,EFI_ACCESS_DENIED,"LOAD_OUT_UNEXPECTED");
    one(EFI_SECURITY_VIOLATION,HANDLE,EFI_SECURITY_VIOLATION,"LOAD_IMAGE");
    one(EFI_SECURITY_VIOLATION,UNCHANGED,EFI_SECURITY_VIOLATION,"LOAD_IMAGE");
    one(EFI_DEVICE_ERROR,UNCHANGED,EFI_DEVICE_ERROR,"LOAD_IMAGE");
    one(EFI_SUCCESS,HANDLE,EFI_SUCCESS,"LOAD_IMAGE");
    one(EFI_SUCCESS,CLEARED,EFI_PROTOCOL_ERROR,"LOAD_IMAGE");
    one(EFI_SUCCESS,UNCHANGED,EFI_PROTOCOL_ERROR,"LOAD_IMAGE");
    EFI_HANDLE image=&stray;
    OABL_BUFFER bytes={.Data=data,.Len=sizeof data,.Cap=sizeof data};
    const char *stage=NULL;
    calls=0;
    dp[0]=MESSAGING_DEVICE_PATH;dp[1]=MSG_USB_DP;
    CHECK(load_verified_report(&disk,path,&bytes,&image,&stage)==EFI_INVALID_PARAMETER);
    CHECK(!image && !calls);
    puts("PASS 10 recovery loader cases: same path and bytes, denied outputs, handle cleanup, rejected USB storage");
}
