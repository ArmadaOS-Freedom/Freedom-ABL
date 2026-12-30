/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026-present Open Handheld Collective
 *   https://github.com/OpenHandheldCollective
 */

/**
  BatteryDiagStore - binds Core/BatteryDiag to misc's two diagnostic slots.

  Slot 0 is the third-last 4 KiB of misc (offset 0xfd000 on a 4 KiB-block
  misc), slot 1 is the second-last 4 KiB (offset 0xfe000). The last 4 KiB
  (offset 0xff000) is the OABLVARS settings store and is never touched here.
  Android BCB and devinfo are also never written.
*/

#ifndef __EFI_BATTERY_DIAG_STORE_H__
#define __EFI_BATTERY_DIAG_STORE_H__

#include "Base/OablBase.h"
#include "Efi/Efi.h"

/* Binds the two slots through UninstallFindMisc/UninstallRead/
 * UninstallWrite and initializes the pure state machine. Returns FALSE if
 * misc is missing/read-only/too small, or if either slot holds foreign or
 * damaged data (writes are then refused). */
BOOLEAN
BatteryDiagStoreInit (VOID);

BOOLEAN
BatteryDiagStoreReady (VOID);

/* Writes the next event to the older slot, flushes, and reads it back;
 * returns FALSE and refuses further writes on any failure. */
BOOLEAN
BatteryDiagStoreRecord (
  IN UINT32 Stage,
  IN UINT64 Revision,
  IN UINT64 Result,
  IN UINT32 Detail
);

/* Writes a version 2 slot containing the complete native 28-byte status. */
BOOLEAN
BatteryDiagStoreRecordNative (
  IN UINT32       Stage,
  IN UINT64       Revision,
  IN UINT64       Result,
  IN CONST UINT32 *Native
);

#endif
