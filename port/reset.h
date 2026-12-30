#pragma once
#include "efi/android_efi.h"

/* EFIResetReason.h, revision 1.2. The entry never calls ClearResetReason. */
typedef struct Reason Reason;
struct Reason {
    UINT64 revision;
    EFI_STATUS (EFIAPI *get)(Reason *,UINT32 *,CHAR16 *,UINT32 *);
    EFI_STATUS (EFIAPI *clear)(Reason *);
};
static EFI_GUID reason_guid={0xa022155a,0x4828,0x4535,{0xa4,0x99,0x11,0xf1,0x52,0x40,0xb9,0x1b}};
