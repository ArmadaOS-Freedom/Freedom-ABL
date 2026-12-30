#include "firmware.h"
#include "bindings.h"
#include "Core/Bls.h"
#include "Base/Print.h"

#define MIB (1024u*1024u)
#define MAX_ENTRIES 16

// Python's signed_catalog emits only byte arrays. Do not use native-endian integers.
typedef struct {
    char id[32];
    UINT8 bls[32],kernel[32],initrd[32],dtb[32];
} Record;

typedef struct {
    UINT8 magic[8],partition[16],config[32];
    Record items[];
} Index;

_Static_assert(sizeof(Index)==56 && sizeof(Record)==160,"catalog ABI");

static BOOLEAN valid_catalog(const UINT8 *data,UINTN length) {
    if (length<sizeof(Index)+sizeof(Record)+64 ||
        length>sizeof(Index)+MAX_ENTRIES*sizeof(Record)+64) return FALSE;
    const Index *cat=(const Index *)data;
    UINTN signed_len=length-64;
    return !((signed_len-sizeof(Index))%sizeof(Record)) &&
           !CompareMem(cat->magic,"FREEDOM1",8) && !CompareMem(cat->partition,esp_part.id,16) &&
           crypto_ed25519_check(data+signed_len,esp_key,data,signed_len)==0;
}

static BOOLEAN read_catalog(EFI_HANDLE disk,const char *path,OABL_BUFFER *raw) {
    return read_file(disk,path,sizeof(Index)+MAX_ENTRIES*sizeof(Record)+64,raw)==EFI_SUCCESS &&
           valid_catalog(raw->Data,raw->Len);
}

#ifdef FABL_LAB_COMMIT
static BOOLEAN follow_commit(EFI_HANDLE disk,const char *catalog_path,const char *record_path,
                             OABL_BUFFER *active,UINT32 generation) {
    static const char domain[]="Freedom/TB323FU/EFI/transition/v1";
    OABL_BUFFER record={0},candidate={0};
    BOOLEAN accepted=FALSE;
    if (read_file(disk,record_path,4096,&record)!=EFI_SUCCESS || record.Len!=4096) goto done;
    for (UINTN i=64;i<record.Len;i++) if (record.Data[i]) goto done;
    if (!read_catalog(disk,catalog_path,&candidate)) goto done;
    UINT8 msg[sizeof(domain)+16+16+32+32+4];
    CopyMem(msg,domain,sizeof(domain));
    CopyMem(msg+sizeof(domain),fabl_part.id,16);
    CopyMem(msg+sizeof(domain)+16,esp_part.id,16);
    UINT8 *old_hash=msg+sizeof(domain)+32;
    UINT8 *new_hash=old_hash+32;
    Sha256(active->Data,active->Len,old_hash);
    Sha256(candidate.Data,candidate.Len,new_hash);
    UINTN length=sizeof(msg)-4;
    if (generation) {
        for (UINTN i=0;i<4;i++) msg[length+i]=(UINT8)(generation>>(8*i));
        length+=4;
    }
    if (!CompareMem(old_hash,new_hash,32) ||
        crypto_ed25519_check(record.Data,commit_key,msg,length)!=0) goto done;
    BufferFree(active);
    *active=candidate;
    candidate=(OABL_BUFFER){0};
    accepted=TRUE;
done:
    BufferFree(&record);
    BufferFree(&candidate);
    return accepted;
}
#endif

#ifdef FABL_LAB_CHECKPOINT
#define BASE_SLOT_SIZE 4096u
#define BASE_SIGNATURE_OFFSET (BASE_SLOT_SIZE-64u)
#define BASE_HEADER_SIZE 48u

static UINT32 read_checkpoint(EFI_HANDLE disk,const char *path,OABL_BUFFER *slot) {
    if (read_file(disk,path,BASE_SLOT_SIZE,slot)!=EFI_SUCCESS || slot->Len!=BASE_SLOT_SIZE) return 0;
    UINT8 *data=slot->Data;
    UINTN length=ReadLe32(data+12);
    UINT32 generation=ReadLe32(data+8);
    if (!generation || length>BASE_SIGNATURE_OFFSET-BASE_HEADER_SIZE ||
        CompareMem(data,"FBLBASE1",8) || CompareMem(data+16,fabl_part.id,16) ||
        CompareMem(data+32,esp_part.id,16)) return 0;
    for (UINTN i=BASE_HEADER_SIZE+length;i<BASE_SIGNATURE_OFFSET;i++) if (data[i]) return 0;
    if (crypto_ed25519_check(data+BASE_SIGNATURE_OFFSET,commit_key,data,BASE_SIGNATURE_OFFSET)!=0 ||
        !valid_catalog(data+BASE_HEADER_SIZE,length)) return 0;
    return generation;
}

static EFI_STATUS checkpoint_catalog(EFI_HANDLE disk,OABL_BUFFER *active,UINT32 *generation) {
    OABL_BUFFER left={0},right={0};
    UINT32 a=read_checkpoint(disk,"\\loader\\base-a.bin",&left);
    UINT32 b=read_checkpoint(disk,"\\loader\\base-b.bin",&right);
    EFI_STATUS result=EFI_NOT_FOUND;
    if (a || b) {
        if (a==b && CompareMem(left.Data,right.Data,BASE_SIGNATURE_OFFSET)) {
            result=EFI_SECURITY_VIOLATION;
        } else {
            const UINT8 *data=a>=b?left.Data:right.Data;
            UINTN length=ReadLe32(data+12);
            UINT8 *copy=AllocatePool(length);
            if (!copy) {
                result=EFI_OUT_OF_RESOURCES;
            } else {
                CopyMem(copy,data+BASE_HEADER_SIZE,length);
                *active=(OABL_BUFFER){.Data=copy,.Len=length,.Cap=length};
                *generation=a>=b?a:b;
                result=EFI_SUCCESS;
            }
        }
    }
    BufferFree(&left);
    BufferFree(&right);
    return result;
}
#endif

static BOOLEAN verified(EFI_HANDLE disk,const char *path,UINTN maximum,
                        const UINT8 *expected,OABL_BUFFER *out) {
    UINT8 hash[32];
    if (read_file(disk,path,maximum,out)!=EFI_SUCCESS) return FALSE;
    Sha256(out->Data,out->Len,hash);
    if (CompareMem(hash,expected,32)) {
        BufferFree(out);
        return FALSE;
    }
    return TRUE;
}

static BOOLEAN sane_path(const char *path,const char *prefix) {
    if (!path || !TextStartsWith(TextOf(path),prefix)) return FALSE;
    for (const char *s=path; *s; ++s) {
        if (*s=='\\' && (s[1]=='\\' || s[1]=='.' || s[1]==0)) return FALSE;
        if (*s<'!' || *s>'~' || *s=='/' || *s==':') return FALSE;
    }
    return TRUE;
}

static BOOLEAN read_entry(EFI_HANDLE disk,const Record *record,BOOT_ENTRY *entry) {
    OABL_BUFFER data={0};
    if (record->id[31] || !entry_id(record->id)) return FALSE;
    char *file=SPrintAlloc("\\loader\\entries\\%s",record->id);
    if (!file) return FALSE;
    BOOLEAN ok=verified(disk,file,16*1024,record->bls,&data);
    FreePool(file);
    if (!ok) return FALSE;
    ok=AsciiStrLen((char *)data.Data)==data.Len &&
       BlsType1Entry(record->id,(OABL_TEXT){(char *)data.Data,data.Len},BLS_ARCH,entry);
    BufferFree(&data);
    if (!ok) return FALSE;
    const BOOT_ENTRY_ACTION *a=&entry->Action;
    return a->Kind==BOOT_ENTRY_ACTION_LINUX && !entry->HasCounter &&
           sane_path(a->Kernel,"\\ostree\\default-") && a->Initrds.Count==1 &&
           sane_path(a->Initrds.Items[0],"\\ostree\\default-") &&
           sane_path(a->Devicetree,"\\dtbs\\qcom\\") && !a->FdtDir &&
           !a->Overlays.Count && a->Cmdline && a->Cmdline[0];
}

static EFI_STATUS select_entry(EFI_HANDLE disk,const Handoff *args,BOOT_ENTRY *entry,Record *matched,
                               LinuxSelection *selection) {
    OABL_BUFFER raw={0},config={0};
    BOOT_ENTRY *entries=NULL;
    char *pattern=NULL;
    UINTN count=0,picked=0;
    const char *error="BAD_CATALOG";
#ifdef FABL_LAB_COMMIT
    UINT32 generation=0;
#endif
#ifdef FABL_LAB_CHECKPOINT
    EFI_STATUS checkpoint=checkpoint_catalog(disk,&raw,&generation);
    if (checkpoint!=EFI_SUCCESS && checkpoint!=EFI_NOT_FOUND) goto done;
#endif
    if (!raw.Data && !read_catalog(disk,"\\loader\\fabl.cat",&raw)) goto done;
#ifdef FABL_LAB_COMMIT
    if (follow_commit(disk,"\\loader\\next.cat","\\loader\\commit.bin",&raw,generation)) {
        selection->trial=TRUE;
        follow_commit(disk,"\\loader\\next2.cat","\\loader\\commit2.bin",&raw,generation);
    }
#endif
    Index *cat=(Index *)raw.Data;
    count=(raw.Len-64-sizeof(Index))/sizeof(Record);
    error="BAD_CONFIG";
    if (!verified(disk,BLS_LOADER_CONF,4096,cat->config,&config) ||
        AsciiStrLen((char *)config.Data)!=config.Len) goto done;
    pattern=BlsLoaderConfDefault((OABL_TEXT){(char *)config.Data,config.Len});
    if (!pattern || (!entry_id(pattern) && !AsciiStrEq(pattern,"armada-*"))) goto done;
    error="BAD_BLS";
    entries=AllocateZeroArray(count,sizeof(*entries));
    if (!entries) goto done;
    for (UINTN i=0;i<count;i++) {
        if (!read_entry(disk,&cat->items[i],&entries[i])) goto done;
        for (UINTN j=0;j<i;j++)
            if (AsciiStrEq(entries[j].Id,entries[i].Id)) goto done;
    }
    BlsSort(entries,count);
    error="BAD_SELECTION";
    if (args->oneshot[31] || (args->oneshot[0] && !entry_id(args->oneshot))) goto done;
    const char *wanted=args->oneshot[0]?args->oneshot:pattern;
    if (!BlsPickDefault(entries,count,wanted,&picked) ||
        !BlsGlob(wanted,entries[picked].Id) || BootEntryIsBad(&entries[picked])) goto done;
    for (UINTN i=0;i<count;i++) {
        if (AsciiStrEq(cat->items[i].id,entries[picked].Id)) {
            *matched=cat->items[i];
            *entry=entries[picked];
            selection->entry_id=entry->Id;
            Sha256(raw.Data,raw.Len,selection->catalog_digest);
            entries[picked]=(BOOT_ENTRY){0};
            error=NULL;
            break;
        }
    }
done:
    if (entries) for (UINTN i=0;i<count;i++) BootEntryFree(&entries[i]);
    FreePool(entries);
    FreePool(pattern);
    BufferFree(&config);
    BufferFree(&raw);
    if (error) {trace(error); return EFI_SECURITY_VIOLATION;}
    trace(entry->Id);
    return EFI_SUCCESS;
}

EFI_STATUS probe_linux(const Handoff *args) {
    EFI_HANDLE disk=volume(&esp_part);
    EFI_LOADED_IMAGE_PROTOCOL *self=GetProtocol(gImageHandle,&gEfiLoadedImageProtocolGuid);
    if (!self || !same_disk(self->DeviceHandle,disk)) {
        trace("NO_ESP");
        return EFI_NOT_FOUND;
    }
    trace("ESP");
    BOOT_ENTRY entry={0};
    Record record;
    LinuxSelection selection={.esp=&esp_part};
    EFI_STATUS rc=select_entry(disk,args,&entry,&record,&selection);
    if (rc!=EFI_SUCCESS) return rc;
    OABL_BUFFER kernel={0},initrd={0},dtb={0};
    BOOT_ENTRY_ACTION *a=&entry.Action;
    rc=EFI_SECURITY_VIOLATION;
    if (!verified(disk,a->Devicetree,2*MIB,record.dtb,&dtb) || dtb.Len<40 ||
        ReadBe32(dtb.Data)!=0xd00dfeed || ReadBe32(dtb.Data+4)!=dtb.Len) {
        trace("BAD_DTB");
    } else if (!verified(disk,a->Initrds.Items[0],128*MIB,record.initrd,&initrd)) {
        trace("BAD_INITRD");
    } else if (!verified(disk,a->Kernel,256*MIB,record.kernel,&kernel)) {
        trace("BAD_KERNEL");
    } else {
        trace("FILES_OK");
        rc=prepare_kernel(disk,a->Kernel,a->Cmdline,&kernel,&initrd,&dtb,&selection);
    }
    BufferFree(&kernel);
    BufferFree(&initrd);
    BufferFree(&dtb);
    BootEntryFree(&entry);
    return rc;
}
