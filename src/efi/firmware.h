#pragma once
#include "policy.h"
#include "Efi/Efi.h"
#include "Base/Memory.h"
#include "Base/Text.h"
#include "Base/Buffer.h"
#include "Core/EfiData.h"
#include "Core/Sha2.h"
#include "monocypher-ed25519.h"

typedef struct {
    Request request;
    char oneshot[32];
} Handoff;

typedef struct {
    const char *entry_id;
    const Binding *esp;
    UINT8 catalog_digest[32];
    BOOLEAN trial;
} LinuxSelection;

void trace(const char *name);
EFI_HANDLE volume(const Binding *expected);
BOOLEAN same_disk(EFI_HANDLE a, EFI_HANDLE b);
BOOLEAN on_provisioned_disk(EFI_HANDLE candidate,const Binding *anchor);
EFI_STATUS read_file(EFI_HANDLE disk, const char *path, UINTN limit, OABL_BUFFER *out);
EFI_STATUS load_verified(EFI_HANDLE disk,const char *path,OABL_BUFFER *bytes,EFI_HANDLE *child);
#ifdef FABL_TB323FU_OBSERVE_12
EFI_STATUS load_verified_report(EFI_HANDLE disk,const char *path,OABL_BUFFER *bytes,
                                EFI_HANDLE *child,const char **stage);
#endif
#ifdef FABL_TB323FU_FILE13
EFI_STATUS prepare_loaded_kernel(EFI_HANDLE disk,EFI_HANDLE image,const char *cmdline,
                                 OABL_BUFFER *initrd,OABL_BUFFER *dtb,
                                 const LinuxSelection *selection);
#endif
EFI_STATUS dispatch(const Handoff *args,EFI_STATUS (*stock)(void));
EFI_STATUS probe_linux(const Handoff *args);
EFI_STATUS selection_dtb(const OABL_BUFFER *source,const LinuxSelection *selection,
                         UINT8 *copy,UINTN capacity);
EFI_STATUS prepare_kernel(EFI_HANDLE disk,const char *path,const char *cmdline,
                          OABL_BUFFER *kernel,OABL_BUFFER *initrd,OABL_BUFFER *dtb,
                          const LinuxSelection *selection);
