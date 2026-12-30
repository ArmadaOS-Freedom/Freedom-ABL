// SPDX-License-Identifier: GPL-3.0-only
// Included by check.c to share its read-only disk, boot services and tracing.
#include "native_disk.h"
#include <Protocol/Security2.h>
static EFI_STATUS EFIAPI authenticate(const EFI_SECURITY2_ARCH_PROTOCOL *this,
                                     const EFI_DEVICE_PATH_PROTOCOL *p,VOID *data,UINTN n,
                                     BOOLEAN policy) {
    CHECK(this && p && data && !policy && held && bulk_pages && final_maps==1 && !auth_calls++);
    CHECK(!memcmp(p,diskpath,42) && n==file_kernel.bytes);
    const UINT8 *file=(const UINT8 *)p+42;
    char *k=BootEntryUefiPath(TextOf(expected_kernel));
    UINTN path_bytes=file[2]+256u*file[3];
    CHECK(file[0]==4 && file[1]==4 && path_bytes==4+2*(strlen(k)+1));
    for (UINTN i=0;i<=strlen(k);i++) CHECK(file[4+2*i]==(UINT8)k[i] && !file[5+2*i]);
    CHECK(!memcmp(file+path_bytes,gUefiEndNode,4));
    free(k);
    UINT8 digest[32];
    Sha256(data,n,digest);
    CHECK(!memcmp(digest,file_kernel.sha256,32));
#ifdef CHECK_TRANSFER
    if (map_case==32) {
        CHECK(42+path_bytes+4<=sizeof queued);
        memcpy(queued,p,42+path_bytes+4);
    }
#endif
    if (map_case==32) return EFI_ACCESS_DENIED;
    if (map_case==35) return EFI_SECURITY_VIOLATION;
    if (map_case==36) ((UINT8 *)data)[n-1]^=1;
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI auth_protocol(EFI_GUID *g,VOID *registration,VOID **out) {
    const EFI_GUID expected=EFI_SECURITY2_ARCH_PROTOCOL_GUID;
    static EFI_SECURITY2_ARCH_PROTOCOL auth={.FileAuthentication=authenticate};
    CHECK(g && !memcmp(g,&expected,sizeof expected) && !registration && out);
    if(map_case==33) return EFI_NOT_FOUND;
    *out=&auth;
    return EFI_SUCCESS;
}
BOOLEAN native_banks(RamPartitionEntry banks[64],UINT32 *n) {
    banks[0]=(RamPartitionEntry){0x80000000,0x80000000};
    banks[1]=(RamPartitionEntry){0x100000000ULL,0x380000000ULL};
    *n=2;
    return TRUE;
}
static unsigned transfers,flips,unprotected;
static unsigned char prefix[64];
static void read_bytes(const char *,UINTN,void *,UINTN);
static const FileRef *flip;
static int drop,changed,no_pages;
static int signed_raw(EFI_LBA lba,UINTN n,VOID *dst) {
    if (n!=65536) return 0;
    transfers++;
    if (!held) unprotected++;
    if (drop) return 1;
    if (changed) bootmedia.MediaId++;
    if (flip==&file_kernel || flip==&file_ramdisk) {
        for (UINTN i=0;i<n;i+=4096)
            if (!memcmp((UINT8 *)dst+i,prefix,sizeof prefix)) {
                ((UINT8 *)dst)[i+30]^=1;
                flips++;
            }
    } else if (flip) {
        UINTN block=flip->spans[0].block;
        if (block>=lba && block-lba<n/4096) {
            ((UINT8 *)dst)[(block-lba)*4096+6]^=1;
            flips++;
        }
    }
    return 0;
}

static void disk_case(const FileRef *target,const char *stage,EFI_STATUS rc) {
    flip=target;transfers=flips=unprotected=auth_calls=0;final_maps=0;last="";
    if (target==&file_kernel || target==&file_ramdisk)
        read_bytes(target==&file_kernel?"kernel":"ramdisk",0,prefix,sizeof prefix);
    EFI_STATUS got=start_measured_freedom();
    if (got!=rc || strcmp(last,stage))
        fprintf(stderr,"disk expected %s got %s rc=%llx transfers=%u\n",stage,last,
                (unsigned long long)got,transfers);
    CHECK(got==rc && !strcmp(last,stage));
    CHECK(!target || flips);
    CHECK(!unprotected);
#ifdef CHECK_TRANSFER
    CHECK(!auth_calls && final_maps>=1);
    CHECK(!backing[0] && !backing[1]);
#else
    CHECK(final_maps==(!strcmp(stage,"ARM64_DATA_CHECKED") ||
                       !strcmp(stage,"ARM64_FINAL_MAP") || !strcmp(stage,"ARM64_RELEASE")));
    CHECK(!auth_calls);
#endif
    CHECK(!bulk_pages && !held && !loads && !starts && !installs && !unloads && !restores);
    if (transfers>=5500) fprintf(stderr,"excessive EXT4 transfers=%u\n",transfers);
    CHECK(transfers<5500);
    printf("Native disk %s reads=%u no OS execution\n",stage,transfers);
}

static void test_signed_disk(void) {
    map_case=0;
    no_pages=1;
    disk_case(NULL,"ARM64_NO_SCRATCH",EFI_OUT_OF_RESOURCES);
    no_pages=0;drop=1;
    disk_case(NULL,"ARM64_IO",EFI_DEVICE_ERROR);
    drop=0;changed=1;
    disk_case(NULL,"ARM64_MEDIA_CHANGED",EFI_MEDIA_CHANGED);
    changed=0;bootmedia.MediaId=1;
    disk_case(&file_binding,"ARM64_BINDING",EFI_SECURITY_VIOLATION);
    disk_case(&file_bls,"ARM64_METADATA",EFI_SECURITY_VIOLATION);
#ifdef FABL_CURRENT_13
    disk_case(&file_pending,"ARM64_METADATA",EFI_SECURITY_VIOLATION);
    disk_case(&file_finished,"ARM64_METADATA",EFI_SECURITY_VIOLATION);
#endif
    disk_case(&file_signature,"ARM64_DISK_REJECTED",EFI_SECURITY_VIOLATION);
    disk_case(&file_manifest,"ARM64_DISK_REJECTED",EFI_SECURITY_VIOLATION);
    disk_case(&file_board,"ARM64_DISK_REJECTED",EFI_SECURITY_VIOLATION);
    disk_case(&file_kernel,"ARM64_DISK_REJECTED",EFI_SECURITY_VIOLATION);
    disk_case(&file_ramdisk,"ARM64_DISK_REJECTED",EFI_SECURITY_VIOLATION);
    DiskCoverage sample={.fixed={{3,10},{8,15},{22,30}},.count=3};
    fabl_disk_compare(&sample,1,24,1);
    fabl_disk_compare(&sample,24,35,0);
    fabl_disk_compare(&sample,35,35,0);
    CHECK(sample.examined==34 && sample.runtime_gap==9 && sample.reserved_gap==5);
    map_case=21;
    disk_case(NULL,"ARM64_DATA_CHECKED",EFI_NOT_READY);
    CHECK(inspected==1);
    extern char freedom_native_report[];
    CHECK(transfers>1000 && strlen(freedom_native_report)==59);
    char tail[10]={0};
    unsigned units=
#ifdef FABL_CURRENT_13
        103350272u >> 16;
#else
        123273216u >> 16;
#endif
    CHECK(!strncmp(freedom_native_report,"v5/",3));
    char fields[48];
    snprintf(fields,sizeof fields,"18VCPP/000003000002000001/0c05fcc401%06x",units*16);
    CHECK(!strncmp(freedom_native_report+9,fields,42));
    snprintf(tail,sizeof tail,"/H800%03x",units);
    CHECK(!strcmp(freedom_native_report+51,tail));
    printf("Native disk held %s\n",freedom_native_report);
    map_case=22;
    disk_case(NULL,"ARM64_DATA_CHECKED",EFI_NOT_READY);
    snprintf(tail,sizeof tail,"/H080%03x",units);
    CHECK(!strcmp(freedom_native_report+51,tail) && arm64_layout=='C' && arm64_pages=='P');
    printf("Native disk pressure %s\n",freedom_native_report);
    map_case=23;
    disk_case(NULL,"ARM64_LAYOUT",EFI_OUT_OF_RESOURCES);
    CHECK(!transfers && !strcmp(freedom_native_report+51,"/-024000") && arm64_layout=='K');
    printf("Native disk persistent %s\n",freedom_native_report);
    map_case=24;
    disk_case(NULL,"ARM64_DATA_CHECKED",EFI_NOT_READY);
    snprintf(fields,sizeof fields,"/0300800302%06x/H080",units*16+1);
    CHECK(inspected==2 && strstr(freedom_native_report,fields));
    map_case=25;
    disk_case(NULL,"ARM64_LAYOUT",EFI_OUT_OF_RESOURCES);
    CHECK(!transfers && arm64_layout=='I' && arm64_pages=='-');
    CHECK(!strncmp(freedom_native_report,"v3/",3));
    map_case=15;
    disk_case(NULL,"ARM64_DATA_CHECKED",EFI_NOT_READY);
    CHECK(arm64_layout=='S' && arm64_pages=='P');
    map_case=17;
    disk_case(NULL,"ARM64_LAYOUT",EFI_OUT_OF_RESOURCES);
    CHECK(!transfers && arm64_pages=='D');
    map_case=19;
    disk_case(NULL,"ARM64_RELEASE",EFI_DEVICE_ERROR);
    CHECK(arm64_pages=='F');
    for(map_case=26;map_case<=31;map_case++) {
        disk_case(NULL,"ARM64_FINAL_MAP",EFI_DEVICE_ERROR);
        CHECK(transfers>1000 && !strncmp(freedom_native_report,"v3/",3));
    }
    // The diagnostic protocol would reject this file, but it is never called.
    map_case=32;
    disk_case(NULL,"ARM64_DATA_CHECKED",EFI_NOT_READY);
    CHECK(!strncmp(freedom_native_report,"v5/",3));
    puts("Native signed EXT4: two paths, pinned metadata, signed disk read, failures closed");
}
