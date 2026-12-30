// SPDX-License-Identifier: GPL-3.0-or-later
// Paired, read-only UEFI 2.11 section 36.3.3 observations. No image in the
// deferred list is loaded, released, copied or sent to the host by this code.
#pragma once
#include <Protocol/DeferredImageLoad.h>

static const char *deferred_result="not_applicable";
const char *freedom_deferred_report(void) { return deferred_result; }

enum DeferredState {D_OK,D_ABSENT,D_READ,D_MULTIPLE,D_INVALID,D_LIMIT};
typedef struct {
    enum DeferredState state;
    EFI_HANDLE handle;
    EFI_DEFERRED_IMAGE_LOAD_PROTOCOL *provider;
    UINTN count, matches, index;
    BOOLEAN option, with_image;
} DeferredView;

// The protocol does not supply the byte length of a returned path. Bound the
// walk to a readable data descriptor and stop at a complete End Entire node.
static int deferred_match(const EFI_DEVICE_PATH_PROTOCOL *candidate,const OABL_BUFFER *full) {
    if (!candidate || !full->Data || full->Len<4 || full->Len>8192) return -1;
    UINTN count=0,stride=0,room=0,addr=(UINTN)candidate;
    UINT8 *map=MemoryMapGet(&count,&stride);
    if (!map) return -1;
    if (stride>=sizeof(EFI_MEMORY_DESCRIPTOR) && count<=((UINTN)-1)/stride) {
        for (UINTN i=0;i<count;i++) {
            const EFI_MEMORY_DESCRIPTOR *m=MEMORY_MAP_AT(map,stride,i);
            if (m->Type!=EfiBootServicesData && m->Type!=EfiRuntimeServicesData &&
                m->Type!=EfiLoaderData) continue;
            if ((m->Attribute & EFI_MEMORY_RP) || addr<m->PhysicalStart ||
                m->NumberOfPages>((UINT64)-1-m->PhysicalStart)/4096u) continue;
            UINT64 end=m->PhysicalStart+4096u*m->NumberOfPages;
            if (end>addr) { room=end-addr; break; }
        }
    }
    FreePool(map);
    if (room>8192) room=8192;
    const UINT8 *p=(const UINT8 *)candidate;
    for (UINTN i=0;room-i>=4;) {
        UINTN step=p[i+2]+256u*p[i+3];
        if (step<4 || step>room-i) return -1;
        if (p[i]==END_DEVICE_PATH_TYPE) {
            if (step!=4 || p[i+1]!=END_ENTIRE_DEVICE_PATH_SUBTYPE) return -1;
            return i+4==full->Len && !CompareMem(p,full->Data,full->Len);
        }
        i+=step;
    }
    return -1;
}

static DeferredView deferred_view(const OABL_BUFFER *full) {
    DeferredView v={.state=D_READ};
    EFI_GUID id=EFI_DEFERRED_IMAGE_LOAD_PROTOCOL_GUID;
    UINTN n=0;
    EFI_HANDLE *handles=NULL;
    if (!gBS->LocateHandleBuffer) return v;
    EFI_STATUS rc=gBS->LocateHandleBuffer(ByProtocol,&id,NULL,&n,&handles);
    if (rc==EFI_NOT_FOUND) { v.state=D_ABSENT; return v; }
    if (rc!=EFI_SUCCESS || !handles) return v;
    if (n==1) v.handle=handles[0];
    // LocateHandleBuffer allocates through Boot Services. OpenABL FreePool
    // is only for its own allocations, which carry a private size header.
    if (gBS->FreePool(handles)!=EFI_SUCCESS) return v;
    if (n>1) { v.state=D_MULTIPLE; return v; }
    if (!v.handle) return v;
    v.provider=GetProtocol(v.handle,&id);
    if (!v.provider || !v.provider->GetImageInfo) return v;
    for (UINTN i=0;i<=32;i++) {
        EFI_DEVICE_PATH_PROTOCOL *p=NULL;
        VOID *image=NULL;
        UINTN bytes=0;
        BOOLEAN boot=FALSE;
        rc=v.provider->GetImageInfo(v.provider,i,&p,&image,&bytes,&boot);
        if (rc==EFI_NOT_FOUND) { v.state=D_OK; return v; }
        if (rc!=EFI_SUCCESS) return v;
        if (i==32) { v.state=D_LIMIT; return v; }
        if ((image==NULL)!=(bytes==0) || boot>1) { v.state=D_INVALID; return v; }
        int match=deferred_match(p,full);
        if (match<0) { v.state=D_INVALID; return v; }
        v.count++;
        if (match) {
            v.index=i;
            v.matches++;
            v.option=boot;
            v.with_image=image!=NULL;
        }
    }
    return v;
}

static const char *deferred_label(DeferredView a,DeferredView b) {
    if (a.state==D_ABSENT && b.state==D_ABSENT) return "absent";
    if (a.state==D_MULTIPLE || b.state==D_MULTIPLE) return "ambiguous";
    if (a.state==D_LIMIT || b.state==D_LIMIT) return "limit";
    if (a.state==D_INVALID || b.state==D_INVALID) return "invalid";
    if (a.state==D_READ || b.state==D_READ) return "read_error";
    if (a.state!=D_OK || b.state!=D_OK || a.handle!=b.handle ||
        a.provider!=b.provider || b.count<a.count) return "changed";
    if (a.matches>1 || b.matches>1) return "ambiguous";
    if (a.matches) return "preexisting";
    if (!b.matches) return b.count ? "no_match" : "empty";
    if (b.index!=a.count || b.count!=a.count+1) return "ambiguous";
    if (b.option) return "other_policy";
    return b.with_image ? "image_added" : "path_added";
}
