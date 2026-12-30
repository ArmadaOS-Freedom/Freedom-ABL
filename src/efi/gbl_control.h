#pragma once
#include "android_efi.h"

/* Read-only consumer of AOSP's GBL EFI boot-control ABI (major 1).
 * Reference: platform/bootable/libbootloader 286cbbbd61ac57ed584eaf666c2638b8299d4456,
 * gbl/docs/gbl_efi_boot_control_protocol.md, gbl/docs/efi_integration.md.
 * No reset, counter update, slot selection or handoff callback is used here.
 */
typedef struct {
    UINT32 suffix;
    UINT8 reason, priority, tries, successful;
} ControlSlot;

typedef struct Control Control;
struct Control {
    UINT64 revision;
    EFI_STATUS (EFIAPI *count)(Control *,UINT8 *);
    EFI_STATUS (EFIAPI *info)(Control *,UINT8,ControlSlot *);
    EFI_STATUS (EFIAPI *current)(Control *,ControlSlot *);
    EFI_STATUS (EFIAPI *unused_set_active)(Control *,UINT8);
    EFI_STATUS (EFIAPI *hardware_mode)(Control *,UINT32 *);
    EFI_STATUS (EFIAPI *unused_loaded)(Control *,const VOID *);
};

_Static_assert(sizeof(ControlSlot)==8 && sizeof(Control)==56,"ARM64 boot-control layout");
_Static_assert(__builtin_offsetof(Control,hardware_mode)==40,"boot-control mode offset");

extern EFI_GUID control_guid;

// A one-shot query can consume the request. Its owner reads it once before
// dispatch, retains the value for Android, and vouches for the provider.
// Do not query hardware_mode() again, even when the prior value was NONE.
typedef struct {
    const Control *provider;
    EFI_STATUS status;
    UINT32 value;
} OriginalMode;

// Only a trusted firmware caller can attest to the source handle, board, mode,
// and original Android continuation. This module cannot establish those by itself.
EFI_STATUS route_from_control(const AndroidMap *map,EFI_HANDLE origin,UINT8 ordinary,
                              UINT8 board_matches,const OriginalMode *captured,
                              EFI_STATUS (*stock)(void));
