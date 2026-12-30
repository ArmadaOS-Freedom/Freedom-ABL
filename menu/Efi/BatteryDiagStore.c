/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026-present Open Handheld Collective
 *   https://github.com/OpenHandheldCollective
 */

#include "Efi/BatteryDiagStore.h"

#include "Base/Buffer.h"
#include "Base/Memory.h"
#include "Core/BatteryDiag.h"
#include "Efi/Serial.h"
#include "Efi/Uninstall.h"

typedef struct {
  EFI_BLOCK_IO_PROTOCOL *BlockIo;
  UINT64                 FirstLba;
  UINTN                  BlocksPerSlot;
  UINT64                 SlotLba[BATTERY_DIAG_SLOT_COUNT];
  UINTN                  SlotBlocks[BATTERY_DIAG_SLOT_COUNT];
} BATTERY_DIAG_STORE;

STATIC BATTERY_DIAG_STORE mStore;
STATIC BATTERY_DIAG_STATE mState;

STATIC UINT64
ReadSlot (
  IN  VOID  *Context,
  IN  UINT32 Slot,
  OUT UINT8 *Buffer
)
{
  BATTERY_DIAG_STORE *Store = (BATTERY_DIAG_STORE *)Context;
  OABL_BUFFER         Data  = {0};
  UINTN               Bytes;
  BOOLEAN             Ok;

  if (Store == NULL || Buffer == NULL ||
      Slot >= BATTERY_DIAG_SLOT_COUNT || Store->BlockIo == NULL) {
    return (UINT64)EFI_INVALID_PARAMETER;
  }
  Bytes = Store->SlotBlocks[Slot] * Store->BlockIo->Media->BlockSize;
  if (!UninstallRead (Store->BlockIo, Store->SlotLba[Slot], Bytes, &Data)) {
    return (UINT64)EFI_DEVICE_ERROR;
  }
  Ok = Data.Len >= BATTERY_DIAG_SLOT_SIZE;
  if (Ok) {
    CopyMem (Buffer, Data.Data, BATTERY_DIAG_SLOT_SIZE);
  }
  BufferFree (&Data);
  return Ok ? 0 : (UINT64)EFI_BAD_BUFFER_SIZE;
}

STATIC UINT64
WriteSlot (
  IN VOID        *Context,
  IN UINT32       Slot,
  IN CONST UINT8 *Buffer
)
{
  BATTERY_DIAG_STORE *Store = (BATTERY_DIAG_STORE *)Context;
  EFI_STATUS          Status;
  UINTN               Bytes;

  if (Store == NULL || Buffer == NULL ||
      Slot >= BATTERY_DIAG_SLOT_COUNT || Store->BlockIo == NULL) {
    return (UINT64)EFI_INVALID_PARAMETER;
  }
  if (Store->BlockIo->Media->ReadOnly) {
    return (UINT64)EFI_WRITE_PROTECTED;
  }
  Bytes = Store->SlotBlocks[Slot] * Store->BlockIo->Media->BlockSize;
  if (Bytes == BATTERY_DIAG_SLOT_SIZE) {
    Status = UninstallWrite (
      Store->BlockIo, Store->SlotLba[Slot], Buffer, Bytes
    );
  } else {
    UINT8 *Copy = AllocateZeroPool (Bytes);
    if (Copy == NULL) {
      return (UINT64)EFI_OUT_OF_RESOURCES;
    }
    CopyMem (Copy, Buffer, BATTERY_DIAG_SLOT_SIZE);
    Status = UninstallWrite (Store->BlockIo, Store->SlotLba[Slot], Copy, Bytes);
    FreePool (Copy);
  }
  return (UINT64)Status;
}

STATIC UINT64
FlushSlots (
  IN VOID *Context
)
{
  BATTERY_DIAG_STORE *Store = (BATTERY_DIAG_STORE *)Context;

  if (Store == NULL || Store->BlockIo == NULL) {
    return (UINT64)EFI_INVALID_PARAMETER;
  }
  return (UINT64)Store->BlockIo->FlushBlocks (Store->BlockIo);
}

BOOLEAN
BatteryDiagStoreInit (VOID)
{
  EFI_BLOCK_IO_PROTOCOL *BlockIo = NULL;
  UINT64                 First   = 0;
  UINT64                 Last    = 0;
  UINTN                  BlockSize;
  UINTN                  SlotBlocks;
  BATTERY_DIAG_IO        Io = {0};

  ZeroMem (&mStore, sizeof (mStore));
  ZeroMem (&mState, sizeof (mState));
  if (!UninstallFindMisc (&BlockIo, &First, &Last, LOG_QUIET)) {
    return FALSE;
  }
  if (BlockIo == NULL || BlockIo->Media->ReadOnly ||
      BlockIo->Media->BlockSize == 0 ||
      BlockIo->Media->BlockSize > BATTERY_DIAG_SLOT_SIZE ||
      BATTERY_DIAG_SLOT_SIZE % BlockIo->Media->BlockSize != 0 ||
      Last < First) {
    return FALSE;
  }
  BlockSize  = BlockIo->Media->BlockSize;
  SlotBlocks = BATTERY_DIAG_SLOT_SIZE / BlockSize;
  if (Last - First + 1 < (UINT64)(3 * SlotBlocks)) {
    return FALSE;
  }
  mStore.BlockIo       = BlockIo;
  mStore.FirstLba      = First;
  mStore.BlocksPerSlot = SlotBlocks;
  /* Slot 0 = third-last 4 KiB (misc offset 0xfd000 for 4K-block misc).
   * Slot 1 = second-last 4 KiB (offset 0xfe000). The last 4 KiB OABLVARS
   * store (offset 0xff000) is not in this table and is never touched. */
  mStore.SlotLba[0]    = Last + 1 - (UINT64)(3 * SlotBlocks);
  mStore.SlotLba[1]    = Last + 1 - (UINT64)(2 * SlotBlocks);
  /* 0xfd000 and 0xfe000 are the third/second-last 4 KiB on 4K misc;
   * 0xff000 (last 4 KiB OABLVARS store) is deliberately not mapped. */
  mStore.SlotBlocks[0] = SlotBlocks;
  mStore.SlotBlocks[1] = SlotBlocks;
  Io.ReadSlot          = ReadSlot;
  Io.WriteSlot         = WriteSlot;
  Io.Flush             = FlushSlots;
  Io.Context           = &mStore;
  return BatteryDiagInit (&mState, &Io);
}

BOOLEAN
BatteryDiagStoreReady (VOID)
{
  return mState.Initialized && mState.Ready;
}

BOOLEAN
BatteryDiagStoreRecord (
  IN UINT32 Stage,
  IN UINT64 Revision,
  IN UINT64 Result,
  IN UINT32 Detail
)
{
  if (!mState.Initialized) {
    BatteryDiagStoreInit ();
  }
  if (!mState.Initialized || !mState.Ready) {
    return FALSE;
  }
  return BatteryDiagRecord (&mState, Stage, Revision, Result, Detail);
}

BOOLEAN
BatteryDiagStoreRecordNative (
  IN UINT32       Stage,
  IN UINT64       Revision,
  IN UINT64       Result,
  IN CONST UINT32 *Native
)
{
  if (!mState.Initialized) {
    BatteryDiagStoreInit ();
  }
  if (!mState.Initialized || !mState.Ready) {
    return FALSE;
  }
  return BatteryDiagRecordNative (&mState, Stage, Revision, Result, Native);
}
