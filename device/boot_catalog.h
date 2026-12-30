// SPDX-License-Identifier: GPL-3.0-or-later
// Inventory only. The only values read are EFI_GLOBAL_VARIABLE Boot#### records.
// No optional data, descriptions, identifiers or paths leave the firmware.
#pragma once

static UINT16 cat16(const UINT8 *p) {
    return (UINT16)(p[0] | ((UINT16)p[1]<<8));
}

static UINT64 cat64(const UINT8 *p) {
    UINT64 n=0;
    for (UINTN i=0;i<8;i++) n|=(UINT64)p[i]<<(8*i);
    return n;
}

static BOOLEAN cat_bytes(const VOID *a,const VOID *b,UINTN len) {
    const UINT8 *x=a,*y=b;
    for (UINTN i=0;i<len;i++) if (x[i]!=y[i]) return FALSE;
    return TRUE;
}

static BOOLEAN cat_name(const CHAR16 *s,const CHAR16 *want) {
    while (*s && *s==*want) {s++;want++;}
    return !*s && !*want;
}

static BOOLEAN cat_number(const CHAR16 *name,UINTN n,UINT16 *out) {
    if (n!=8 || !cat_bytes(name,L"Boot",4*sizeof(CHAR16))) return FALSE;
    UINT16 id=0;
    for (UINTN i=4;i<n;i++) {
        CHAR16 c=name[i];
        if (c>='0' && c<='9') c-='0';
        else if (c>='A' && c<='F') c=c-'A'+10;
        else if (c>='a' && c<='f') c=c-'a'+10;
        else return FALSE;
        id=(UINT16)((id<<4)|c);
    }
    *out=id;
    return TRUE;
}

static BOOLEAN cat_path(const UINT8 *p,UINTN bytes,const char *expected) {
    // Paths are ASCII in the two build-time pinned, signed Freedom profiles.
    for (UINTN i=0;i<bytes;i+=2) {
        UINT16 c=cat16(p+i);
        if (!*expected) return !c && i+2==bytes;
        if (c!=(UINT16)(*expected=='/'?'\\':*expected)) return FALSE;
        expected++;
    }
    return FALSE;
}

static BOOLEAN cat_kernel(const UINT8 *p,UINTN bytes,const char *expected) {
    // /boot is an on-volume alias for / on this specific ARMADA_BOOT.
    return cat_path(p,bytes,expected) ||
        (cat_bytes(expected,"/boot/",6) && cat_path(p,bytes,expected+5));
}

typedef struct {
    UINT8 controls,total,active,internal,matches;
} BootCatalog;

static BOOLEAN cat_entry(BootCatalog *t,const UINT8 *p,UINTN size,
                         const Binding *vol,const char *k12,const char *k13) {
    // EFI_LOAD_OPTION is packed, including its unaligned device path.
    if (size<12) return FALSE;
    BOOLEAN active=(cat16(p)&0x1f01u)==1;
    UINTN len=cat16(p+4),pos=6;
    while (pos+2<=size && cat16(p+pos)) pos+=2;
    if (pos+2>size || len<4 || len>size-pos-2) return FALSE;
    pos+=2;
    UINTN end=pos+len;
    BOOLEAN hd=FALSE,internal=FALSE,file=FALSE;
    UINT8 match=0;
    while (end-pos>=4) {
        const UINT8 *q=p+pos;
        UINTN bytes=cat16(q+2);
        if (bytes<4 || bytes>end-pos) return FALSE;
        pos+=bytes;
        if (q[0]==0x7f) {
            // Don't combine separate paths or multiple device instances.
            if (bytes!=4 || q[1]!=0xff || pos!=end) return FALSE;
            if (active) {
                t->active++;
                if (internal) {t->internal++;t->matches|=match;}
            }
            return TRUE;
        }
        if (q[0]==4 && q[1]==1) {
            if (hd || file || bytes!=42) return FALSE;
            hd=TRUE;
            internal=q[40]==2 && q[41]==2 && cat_bytes(q+24,vol->id,16) &&
                     cat64(q+8)==vol->start && cat64(q+16)==vol->blocks;
        } else if (q[0]==4 && q[1]==4) {
            if (file || bytes<6 || bytes%2 || cat16(q+bytes-2)) return FALSE;
            for (UINTN i=4;i<bytes-2;i+=2) if (!cat16(q+i)) return FALSE;
            file=TRUE;
            if (internal) {
                if (cat_kernel(q+4,bytes-4,k12)) match=1;
                if (cat_kernel(q+4,bytes-4,k13)) match=2;
            }
        } else if (hd || file) return FALSE;
    }
    return FALSE;
}

static void cat_clear(VOID *ptr,UINTN size) {
    volatile UINT8 *p=ptr;
    while (size--) *p++=0;
}

static char cat_scan(EFI_RUNTIME_SERVICES *rt,const EFI_GUID *global,const Binding *vol,
                     const char *k12,const char *k13,BootCatalog *t,
                     CHAR16 *name,UINTN cap,UINT8 *opt,UINTN optcap) {
    if (!rt || !rt->GetNextVariableName || !rt->GetVariable) return 'U';
    EFI_GUID guid={0};
    UINT16 known[32];
    name[0]=0;
    for (UINTN count=0;count<256;count++) {
        UINTN bytes=cap;
        EFI_STATUS rc=rt->GetNextVariableName(&bytes,name,&guid);
        if (rc==EFI_NOT_FOUND) return 'E';
        if (rc==EFI_BUFFER_TOO_SMALL) return 'M';
        if (rc==EFI_UNSUPPORTED) return 'U';
        if (rc!=EFI_SUCCESS) return 'R';
        if (bytes<4 || bytes>cap || bytes%2) return 'F';
        UINTN n=0;
        while (n<bytes/2 && name[n]) n++;
        if (!n || n==bytes/2) return 'F';
        if (!cat_bytes(&guid,global,sizeof guid)) continue;
        if (cat_name(name,L"SecureBoot")) t->controls|=1;
        if (cat_name(name,L"SetupMode")) t->controls|=2;
        UINT16 number;
        if (!cat_number(name,n,&number)) continue;
        if (t->total==32) return 'L';
        for (UINTN i=0;i<t->total;i++) if (known[i]==number) return 'D';
        known[t->total++]=number;
        UINTN size=optcap;
        // Don't change the enumeration cursor while inspecting the option.
        CHAR16 key[9];
        for (UINTN i=0;i<9;i++) key[i]=name[i];
        EFI_GUID option_guid=*global;
        rc=rt->GetVariable(key,&option_guid,NULL,&size,opt);
        if (rc==EFI_BUFFER_TOO_SMALL) return 'M';
        if (rc!=EFI_SUCCESS) return 'R';
        if (size>optcap || !cat_entry(t,opt,size,vol,k12,k13)) return 'F';
        cat_clear(opt,size);
    }
    return 'L';
}

static void boot_catalog(EFI_RUNTIME_SERVICES *rt,const EFI_GUID *global,const Binding *vol,
                         const char *k12,const char *k13,char out[32]) {
    static CHAR16 name[512];
    static UINT8 option[4096];
    BootCatalog t={0};
    char status=cat_scan(rt,global,vol,k12,k13,&t,name,sizeof name,option,sizeof option);
    cat_clear(name,sizeof name);
    cat_clear(option,sizeof option);
    const char *digits="0123456789abcdef";
    const UINT8 counts[]={t.total,t.active,t.internal};
    UINTN n=0;
    out[n++]='v';out[n++]='1';out[n++]='/';out[n++]=status;
    out[n++]='/';out[n++]=digits[t.controls];
    for (UINTN i=0;i<3;i++) {
        out[n++]='/';
        out[n++]=digits[counts[i]>>4];out[n++]=digits[counts[i]&15];
    }
    out[n++]='/';out[n++]=digits[t.matches];out[n]=0;
}
