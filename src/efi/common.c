#include "firmware.h"
#include "android_efi.h"
#include "Base/Print.h"
#ifdef FABL_TB323FU_DEFER_LOG
#include "deferred_efi.h"
#endif

void trace(const char *name) {
    if (!gST->ConOut) return;
    CHAR16 line[96] = L"R41:";
    UINTN len=4;
    while (*name && len<92) line[len++]=(UINT8)*name++;
    line[len++]='\r';
    line[len++]='\n';
    line[len]=0;
    gST->ConOut->OutputString(gST->ConOut,line);
}

// Accept the standard GPT protocol or Qualcomm's partition record, never a FAT label.
static EFI_GUID qcom_record = {
    0xfe2555be,0xd716,0x4686,{0xb9,0xd0,0x79,0xdb,0x59,0x21,0xb7,0x0d}
};

static UINTN path_length(EFI_DEVICE_PATH_PROTOCOL *node, int *external) {
    UINTN used=0;
    if (!node) return 0;
    while (used<4096) {
        UINTN n=node->Length[0]+256u*node->Length[1];
        if (n<4 || n>4096-used) return 0;
        if (node->Type==END_DEVICE_PATH_TYPE)
            return node->SubType==END_ENTIRE_DEVICE_PATH_SUBTYPE && n==4 ? used+4 : 0;
        if (node->Type==MESSAGING_DEVICE_PATH &&
            (node->SubType==MSG_USB_DP || node->SubType==MSG_USB_CLASS_DP ||
             node->SubType==MSG_USB_WWID_DP || node->SubType==MSG_SD_DP)) *external=1;
        node=(EFI_DEVICE_PATH_PROTOCOL *)((UINT8 *)node+n);
        used+=n;
    }
    return 0;
}

// UEFI places the partition's HD() node after the disk's device path.
// Matching the full parent path excludes a cloned ESP on another fixed drive.
BOOLEAN same_disk(EFI_HANDLE a, EFI_HANDLE b) {
    if (!a || !b || a==b) return FALSE;
    EFI_DEVICE_PATH_PROTOCOL *x=GetProtocol(a,&gEfiDevicePathProtocolGuid);
    EFI_DEVICE_PATH_PROTOCOL *y=GetProtocol(b,&gEfiDevicePathProtocolGuid);
    int external=0;
    UINTN n=path_length(x,&external);
    UINTN m=path_length(y,&external);
    UINTN tail=sizeof(HARDDRIVE_DEVICE_PATH)+4;
    if (external || n!=m || n<=tail) return FALSE;
    return CompareMem(x,y,n-tail)==0;
}

static EFI_HANDLE locate(const Binding *expected,BOOLEAN filesystem) {
    EFI_HANDLE *list=NULL;
    UINTN count=LocateHandles(&gEfiBlockIoProtocolGuid,&list);
    if (!count || count>1024) {
        if (list) gBS->FreePool(list);
        return NULL;
    }
    Candidate *items=AllocateZeroArray(count,sizeof(*items));
    if (!items) {
        gBS->FreePool(list);
        return NULL;
    }
    for (UINTN i=0;i<count;i++) {
        EFI_HANDLE h=list[i];
        EFI_BLOCK_IO_PROTOCOL *io=GetProtocol(h,&gEfiBlockIoProtocolGuid);
        EFI_PARTITION_INFO_PROTOCOL *info=GetProtocol(h,&gEfiPartitionInfoProtocolGuid);
        EFI_PARTITION_ENTRY *raw=GetProtocol(h,&qcom_record);
        if (!io || !io->Media || !io->Media->LogicalPartition) continue;
        EFI_PARTITION_ENTRY p;
        if (info && info->Type==PARTITION_TYPE_GPT)
            CopyMem(&p,&info->Info.Gpt,sizeof p);
        else if (!info && raw)
            CopyMem(&p,raw,sizeof p);
        else
            continue;
        Candidate *c=&items[i];
        int external=io->Media->RemovableMedia;
        UINT8 *dp=GetProtocol(h,&gEfiDevicePathProtocolGuid);
        UINTN len=path_length((EFI_DEVICE_PATH_PROTOCOL *)dp,&external);
        c->internal=!external;
        c->logical=1;
        c->block_size=io->Media->BlockSize;
        CopyMem(c->part.kind,&p.PartitionTypeGUID,16);
        CopyMem(c->part.id,&p.UniquePartitionGUID,16);
        for (unsigned j=0;j<36;j++)
            c->part.name[j]=p.PartitionName[j]<128 ? (char)p.PartitionName[j] : '?';
        c->part.start=p.StartingLBA;
        c->part.blocks=p.EndingLBA-p.StartingLBA+1;
        if (len<=sizeof(HARDDRIVE_DEVICE_PATH)+4 || p.EndingLBA<p.StartingLBA ||
            (info && raw && CompareMem(&p,raw,sizeof p))) continue;
        HARDDRIVE_DEVICE_PATH hd;
        CopyMem(&hd,dp+len-4-sizeof hd,sizeof hd);
        if (hd.Header.Type!=MEDIA_DEVICE_PATH || hd.Header.SubType!=MEDIA_HARDDRIVE_DP ||
            hd.Header.Length[0]!=sizeof hd || hd.Header.Length[1]!=0 ||
            hd.SignatureType!=SIGNATURE_TYPE_GUID || CompareMem(hd.Signature,c->part.id,16) ||
            hd.PartitionStart!=c->part.start || hd.PartitionSize!=c->part.blocks ||
            io->Media->LastBlock+1!=c->part.blocks) continue;
        c->handle=h;
        c->available=io->Media->MediaPresent && (!filesystem || GetProtocol(h,&gEfiSimpleFileSystemProtocolGuid));
    }
    EFI_HANDLE chosen=choose_volume(expected,items,count);
    FreePool(items);
    gBS->FreePool(list);
    return chosen;
}

EFI_HANDLE metadata_volume(const Binding *expected,UINT64 *attributes) {
    if (!expected) return NULL;
    EFI_HANDLE h=locate(expected,FALSE);
    if (!h || !attributes) return h;
    EFI_PARTITION_INFO_PROTOCOL *info=GetProtocol(h,&gEfiPartitionInfoProtocolGuid);
    EFI_PARTITION_ENTRY *qcom=GetProtocol(h,&qcom_record);
    if (info && info->Type==PARTITION_TYPE_GPT)
        *attributes=info->Info.Gpt.Attributes;
    else if (!info && qcom)
        *attributes=qcom->Attributes;
    else return NULL;
    return h;
}

EFI_HANDLE volume(const Binding *expected) {
    return locate(expected,TRUE);
}

// Only the partition record and parent device path are used. No data blocks
// from the existing Android partition are read, opened or mounted.
BOOLEAN on_provisioned_disk(EFI_HANDLE candidate,const Binding *anchor) {
    EFI_HANDLE existing=locate(anchor,FALSE);
    return existing && same_disk(existing,candidate);
}

EFI_STATUS read_file(EFI_HANDLE disk,const char *path,UINTN limit,OABL_BUFFER *out) {
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs=GetProtocol(disk,&gEfiSimpleFileSystemProtocolGuid);
    EFI_FILE_PROTOCOL *root=NULL,*file=NULL;
    *out=(OABL_BUFFER){0};
    if (!fs) return EFI_NOT_FOUND;
    EFI_STATUS rc=fs->OpenVolume(fs,&root);
    if (rc!=EFI_SUCCESS) return rc;
    UINTN units=0;
    CHAR16 *wide=Utf16FromText(TextOf(path),&units);
    rc=wide ? root->Open(root,&file,wide,EFI_FILE_MODE_READ,0) : EFI_OUT_OF_RESOURCES;
    FreePool(wide);
    root->Close(root);
    if (rc!=EFI_SUCCESS) return rc;
    UINT64 info_buf[80];
    UINTN n=sizeof info_buf;
    EFI_FILE_INFO *info=(EFI_FILE_INFO *)info_buf;
    rc=file->GetInfo(file,&gEfiFileInfoGuid,&n,info);
    if (rc!=EFI_SUCCESS) goto done;
    if (n<SIZE_OF_EFI_FILE_INFO || !info->FileSize || info->FileSize>limit ||
        (info->Attribute&EFI_FILE_DIRECTORY)) {
        rc=EFI_BAD_BUFFER_SIZE;
        goto done;
    }
    n=(UINTN)info->FileSize;
    out->Data=AllocatePool(n+1);
    if (!out->Data) {rc=EFI_OUT_OF_RESOURCES; goto done;}
    rc=file->Read(file,&n,out->Data);
    if (rc!=EFI_SUCCESS || n!=info->FileSize) {
        BufferFree(out);
        rc=EFI_DEVICE_ERROR;
        goto done;
    }
    out->Data[n]=0;
    out->Len=n;
    out->Cap=n+1;
done:
    file->Close(file);
    return rc;
}

// Give the firmware the very bytes verified by the caller and their complete path.
#ifdef FABL_TB323FU_OBSERVE_12
EFI_STATUS load_verified_report(EFI_HANDLE disk,const char *path,OABL_BUFFER *bytes,
                                EFI_HANDLE *child,const char **stage) {
    *stage="LOAD_IMAGE";
#else
EFI_STATUS load_verified(EFI_HANDLE disk,const char *path,OABL_BUFFER *bytes,EFI_HANDLE *child) {
#endif
    EFI_STATUS rc=EFI_INVALID_PARAMETER;
    int external=0;
    EFI_DEVICE_PATH_PROTOCOL *dp=GetProtocol(disk,&gEfiDevicePathProtocolGuid);
    UINTN len=path_length(dp,&external);
    OABL_BUFFER node={0},full={0};
    *child=NULL;
    if (len && !external && UefiFilePathNode(path,&node) &&
        UefiJoin((OABL_BYTES[]){{(UINT8 *)dp,len},BufferBytes(&node)},2,&full)) {
#ifdef FABL_TB323FU_DEFER_LOG
        deferred_result="not_applicable";
        DeferredView before=deferred_view(&full);
#endif
#ifdef FABL_TB323FU_OBSERVE_12
        // ImageHandle is OUT-only. A denied image never supplies a usable handle.
        UINT8 marker=0;
        *child=(EFI_HANDLE)&marker;
#endif
        rc=gBS->LoadImage(FALSE,gImageHandle,(EFI_DEVICE_PATH_PROTOCOL *)full.Data,
                          bytes->Data,bytes->Len,child);
#ifdef FABL_TB323FU_DEFER_LOG
        if (rc==EFI_ACCESS_DENIED)
            deferred_result=deferred_label(before,deferred_view(&full));
#endif
#ifdef FABL_TB323FU_OBSERVE_12
        BOOLEAN untouched=(*child==(EFI_HANDLE)&marker);
        if (rc==EFI_ACCESS_DENIED) {
            *stage=untouched ? "LOAD_OUT_UNCHANGED" :
                   *child ? "LOAD_OUT_UNEXPECTED" : "LOAD_OUT_NULL";
            *child=NULL;
        }
        if (untouched) *child=NULL;
        if (rc==EFI_SUCCESS && !*child) rc=EFI_PROTOCOL_ERROR;
#endif
        if (rc!=EFI_SUCCESS && *child) {
            gBS->UnloadImage(*child);
            *child=NULL;
        }
    }
    BufferFree(&node);
    BufferFree(&full);
    return rc;
}
