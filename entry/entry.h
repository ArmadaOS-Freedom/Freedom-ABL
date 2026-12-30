#pragma once
#include "efi/gbl_control.h"

/* In-process binding supplied by a platform port. Never decode function
 * pointers, handles or trusted boot reasons from an ESP file or LoadOptions. */
typedef struct {
    const AndroidMap *map;
    EFI_HANDLE parent;
    EFI_HANDLE child;
    EFI_HANDLE source;
    OriginalMode captured;
    UINT8 ordinary;
    UINT8 board_matches;
} PlatformSession;

EFI_STATUS platform_session(EFI_HANDLE image, const EFI_LOADED_IMAGE_PROTOCOL *li,
                            PlatformSession *out);
