// SPDX-License-Identifier: GPL-3.0-only
// Host observer only. The signed files remain non-executable in this process.
extern void inspect_handoff(const VOID *,UINT64,UINT64,UINT64,UINT64);
extern const char *freedom_deferred_report(void);
BOOLEAN boot_el_supported(void) {return TRUE;}

static EFI_STATUS EFIAPI queue_list(EFI_LOCATE_SEARCH_TYPE type,EFI_GUID *guid,VOID *key,
                                     UINTN *n,EFI_HANDLE **out) {
    CHECK(type==ByProtocol && !memcmp(guid,&queue_guid,sizeof queue_guid) && !key);
    if (map_case!=32) return EFI_NOT_FOUND;
    *n=1;
    *out=malloc(sizeof **out);
    CHECK(*out);
    **out=&queue;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI queue_free(VOID *data) {free(data);return EFI_SUCCESS;}

static EFI_STATUS EFIAPI query_queue(EFI_DEFERRED_IMAGE_LOAD_PROTOCOL *self,UINTN i,
                                      EFI_DEVICE_PATH_PROTOCOL **path,VOID **data,
                                      UINTN *size,BOOLEAN *option) {
    CHECK(self==&queue && map_case==32);
    if (!auth_calls || i) return EFI_NOT_FOUND;
    *path=(EFI_DEVICE_PATH_PROTOCOL *)queued;
    *data=NULL;
    *size=0;
    *option=FALSE;
    return EFI_SUCCESS;
}

VOID *boot_pointer(UINT64 address) {
    for (UINTN i=0;i<held;i++)
        if (address>=live[i] && address-live[i]<4096*extent[i] && backing[i])
            return backing[i]+(address-live[i]);
    abort();
}

static EFI_STATUS EFIAPI stop_services(EFI_HANDLE image,UINTN key) {
    CHECK(image==&parent && key==(UINTN)(100+final_maps) && final_maps==3+exits);
    CHECK(codes==1 && !auth_calls && !resets && !enters && ++exits<=2);
    if (map_case==41 || map_case==43 || (map_case==15 && exits==1)) return EFI_INVALID_PARAMETER;
    if (map_case==42) return EFI_DEVICE_ERROR;
    return EFI_SUCCESS;
}

static VOID EFIAPI cold_reset(EFI_RESET_TYPE type,EFI_STATUS status,UINTN bytes,VOID *info) {
    CHECK(type==EfiResetCold && !status && !bytes && !info && exits && !enters && !resets++);
}

void fabl_enter_linux(UINT64 kernel,UINT64 dt,UINT64 image,UINT64 rd,UINT64 tail) {
    CHECK(!enters++ && !resets && held==2 && exits && codes==1 && !auth_calls);
    CHECK(kernel==live[0] && image==4096*extent[0] && image>=native_image_bytes);
    CHECK(rd==live[1] && tail==4096*extent[1] && dt==rd+tail-256*1024);
    CHECK(dt==rd+(((UINT64)file_ramdisk.bytes+65535)&~65535ULL));
    UINT8 digest[32];
    Sha256(backing[0],file_kernel.bytes,digest);
    CHECK(!memcmp(digest,file_kernel.sha256,32));
    Sha256(backing[1],file_ramdisk.bytes,digest);
    CHECK(!memcmp(digest,file_ramdisk.sha256,32));
    for(UINTN i=file_kernel.bytes;i<image;i++) CHECK(!backing[0][i]);
    for(UINTN i=file_ramdisk.bytes;i<dt-rd;i++) CHECK(!backing[1][i]);
    inspect_native_memory(boot_pointer(dt),map_case);
    inspect_handoff(boot_pointer(dt),kernel,image,rd,tail);
    printf("BLS #%d: Image=%lu initrd=%u DTB=0x%llx verified, exit attempts=%d, observer only\n",
#ifdef FABL_CURRENT_13
           13,
#else
           12,
#endif
           (unsigned long)image,file_ramdisk.bytes,(unsigned long long)dt,exits);
}

static void check_boot(int scenario,const char *stage,EFI_STATUS status,
                       int code,int exit_count,int observed,int reset) {
    map_case=scenario;
    enters=exits=resets=codes=0;
    ramdisk_copy=checked_kernel=NULL;
    rootmedia.MediaId=1;
    disk_case(NULL,stage,status);
    CHECK(!strcmp(freedom_deferred_report(),"not_applicable"));
    CHECK(codes==code && exits==exit_count && enters==observed && resets==reset);
}

static void test_transfer(EFI_BOOT_SERVICES *bs) {
    EFI_RUNTIME_SERVICES rt={.ResetSystem=cold_reset};
    gRT=&rt;
    check_boot(21,"ARM64_BOOT_SERVICES",EFI_UNSUPPORTED,0,0,0,0);
    bs->ExitBootServices=stop_services;
    queue.GetImageInfo=query_queue;
    bs->LocateHandleBuffer=queue_list;
    bs->FreePool=queue_free;
    check_boot(21,"ARM64_BOOT_TREE",EFI_ABORTED,1,1,1,0);
    check_boot(15,"ARM64_BOOT_TREE",EFI_ABORTED,1,2,1,0);
    // A diagnostic Security2 rejection must not block the signed native kernel.
    check_boot(32,"ARM64_BOOT_TREE",EFI_ABORTED,1,1,1,0);
    check_boot(37,"ARM64_BOOT_PAGES",EFI_OUT_OF_RESOURCES,1,0,0,0);
    // XP on the target code pages is irrelevant once the native entry disables the MMU.
    check_boot(38,"ARM64_BOOT_TREE",EFI_ABORTED,1,1,1,0);
    check_boot(46,"ARM64_BOOT_MEMORY_CODE_TYPE",EFI_DEVICE_ERROR,1,0,0,0);
    check_boot(47,"ARM64_BOOT_MEMORY_CODE_WB",EFI_DEVICE_ERROR,1,0,0,0);
    // WP is a cache/capability bit in UEFI 2.5+, not RO write protection.
    check_boot(48,"ARM64_BOOT_TREE",EFI_ABORTED,1,1,1,0);
    check_boot(49,"ARM64_BOOT_MEMORY_CODE_RO",EFI_DEVICE_ERROR,1,0,0,0);
    check_boot(50,"ARM64_BOOT_MEMORY_CODE_RP",EFI_DEVICE_ERROR,1,0,0,0);
    check_boot(51,"ARM64_BOOT_MEMORY_DATA_TYPE",EFI_DEVICE_ERROR,1,0,0,0);
    check_boot(52,"ARM64_BOOT_MEMORY_MAP",EFI_DEVICE_ERROR,1,0,0,0);
    check_boot(53,"ARM64_BOOT_MEMORY_SPAN",EFI_DEVICE_ERROR,1,0,0,0);
    check_boot(39,"ARM64_BOOT_TREE",EFI_COMPROMISED_DATA,1,0,0,0);
    check_boot(40,"ARM64_BOOT_SOURCE",EFI_SECURITY_VIOLATION,0,0,0,0);
    check_boot(41,"ARM64_BOOT_TREE",EFI_DEVICE_ERROR,1,2,0,1);
    check_boot(42,"ARM64_BOOT_TREE",EFI_DEVICE_ERROR,1,1,0,1);
    check_boot(43,"ARM64_BOOT_TREE",EFI_DEVICE_ERROR,1,1,0,1);
    check_boot(44,"ARM64_BOOT_IMAGE",EFI_SECURITY_VIOLATION,1,0,0,0);
    check_boot(45,"ARM64_MEDIA_CHANGED",EFI_MEDIA_CHANGED,0,0,0,0);
    gRT=NULL;
    puts("PASS native boot observer: 21 scenarios, no OS execution");
}
