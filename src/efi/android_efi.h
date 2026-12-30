#pragma once
#include "firmware.h"
#include "android_state.h"

typedef struct {
    const Binding *efisp, *boot[2], *abl[2], *misc;
} AndroidMap;

// All observations are needed from the platform before a stock boot attempt.
// Unknown source, board, mode or slot means there is no Linux boot decision.
typedef struct {
    EFI_HANDLE source;
    UINT8 current_slot, ordinary, board_matches;
} BootContext;

EFI_HANDLE metadata_volume(const Binding *expected,UINT64 *attributes);
EFI_STATUS route_from_efi(const AndroidMap *map,const BootContext *ctx,EFI_STATUS (*stock)(void));
