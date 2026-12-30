/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026-present Open Handheld Collective
 *   https://github.com/OpenHandheldCollective
 */

/**
  BatteryDiag - two independent 4 KiB diagnostic slots in misc.

  The slots are the third-last (0xfd000) and second-last (0xfe000) 4 KiB of
  misc. The last 4 KiB (0xff000) is OpenABL's OABLVARS settings store and is
  never touched here. Each slot has its own magic, version, size, CRC and
  fixed little-endian event payload:

      0  Magic "OABLDIAG" (8)
      8  UINT16 Version (1)
     10  UINT16 Size (4096)
     12  UINT32 CRC-32 of bytes 16..4095
     16  UINT64 Sequence
     24  UINT32 Stage
     28  UINT32 Detail
     32  UINT64 Revision
     40  UINT64 Result
     48..4095 must be zero

  Records alternate between the older slot with Sequence = max(valid)+1.
  Every write is flushed and read back (CRC and Sequence) before the next
  firmware call may proceed. Pure encoding/validation and the slot state
  machine live here so host tests can run them; Efi/BatteryDiagStore binds
  them to the block device through UninstallFindMisc/Read/Write.
*/

#ifndef __CORE_BATTERY_DIAG_H__
#define __CORE_BATTERY_DIAG_H__

#include "Base/OablBase.h"

#define BATTERY_DIAG_SLOT_SIZE   4096
#define BATTERY_DIAG_SLOT_FIXED  48
#define BATTERY_DIAG_SLOT_FIXED_V2 80
#define BATTERY_DIAG_VERSION     1
#define BATTERY_DIAG_VERSION_V2  2
#define BATTERY_DIAG_NATIVE_VALUES 7
#define BATTERY_DIAG_MAGIC       "OABLDIAG"
#define BATTERY_DIAG_MAGIC_LEN   8
#define BATTERY_DIAG_SLOT_COUNT  2

/* 0 = misc offset 0xfd000 (third last 4 KiB), 1 = 0xfe000 (second last). */
#define BATTERY_DIAG_SLOT_OLDER 0u
#define BATTERY_DIAG_SLOT_NEWER 1u

#define BATTERY_DIAG_OFF_MAGIC    0
#define BATTERY_DIAG_OFF_VERSION  8
#define BATTERY_DIAG_OFF_SIZE     10
#define BATTERY_DIAG_OFF_CRC      12
#define BATTERY_DIAG_OFF_SEQUENCE 16
#define BATTERY_DIAG_OFF_STAGE    24
#define BATTERY_DIAG_OFF_DETAIL   28
#define BATTERY_DIAG_OFF_REVISION 32
#define BATTERY_DIAG_OFF_RESULT   40
#define BATTERY_DIAG_OFF_NATIVE   48

typedef struct {
  UINT64 Sequence;
  UINT32 Stage;
  UINT32 Detail;
  UINT64 Revision;
  UINT64 Result;
  UINT16 Version;
  UINT16 Reserved;
  UINT32 Native[BATTERY_DIAG_NATIVE_VALUES];
} BATTERY_DIAG_EVENT;

/* Abstract storage used by the pure Core state machine. Each returns 0 on
 * success, or a caller-defined nonzero error value (EFI_STATUS on UEFI). */
typedef UINT64 (*BATTERY_DIAG_READ_SLOT) (
  IN VOID *Context, IN UINT32 Slot, OUT UINT8 *Buffer
);
typedef UINT64 (*BATTERY_DIAG_WRITE_SLOT) (
  IN VOID *Context, IN UINT32 Slot, IN CONST UINT8 *Buffer
);
typedef UINT64 (*BATTERY_DIAG_FLUSH_SLOT) (IN VOID *Context);

typedef struct {
  BATTERY_DIAG_READ_SLOT  ReadSlot;
  BATTERY_DIAG_WRITE_SLOT WriteSlot;
  BATTERY_DIAG_FLUSH_SLOT Flush;
  VOID                   *Context;
} BATTERY_DIAG_IO;

typedef struct {
  BOOLEAN           Initialized;
  BOOLEAN           Ready;
  BOOLEAN           Valid[BATTERY_DIAG_SLOT_COUNT];
  BOOLEAN           Blank[BATTERY_DIAG_SLOT_COUNT];
  UINT64            Sequence[BATTERY_DIAG_SLOT_COUNT];
  UINT64            MaxSequence;
  BOOLEAN           HasEvent;
  BATTERY_DIAG_EVENT LastEvent;
  BATTERY_DIAG_IO   Io;
  UINT8             Scratch[BATTERY_DIAG_SLOT_SIZE];
} BATTERY_DIAG_STATE;

/* Explicit little-endian encoding of a slot: header, CRC and zero tail.
 * Always writes all 4096 bytes. */
VOID
BatteryDiagEncodeSlot (
  OUT UINT8              Slot[BATTERY_DIAG_SLOT_SIZE],
  IN CONST BATTERY_DIAG_EVENT *Event
);

/* Version 2 appends seven UINT32 native battery fields at byte 48. */
VOID
BatteryDiagEncodeNativeSlot (
  OUT UINT8              Slot[BATTERY_DIAG_SLOT_SIZE],
  IN CONST BATTERY_DIAG_EVENT *Event,
  IN CONST UINT32        Native[BATTERY_DIAG_NATIVE_VALUES]
);

/* TRUE when Slot is all 0x00 or all 0xFF. */
BOOLEAN
BatteryDiagSlotBlank (IN CONST UINT8 Slot[BATTERY_DIAG_SLOT_SIZE]);

/* Validates magic/version/size/CRC/zero tail and decodes Event. */
BOOLEAN
BatteryDiagParseSlot (
  IN CONST UINT8 Slot[BATTERY_DIAG_SLOT_SIZE],
  OUT BATTERY_DIAG_EVENT *Event
);

/* TRUE when Slot starts with this module's magic. */
BOOLEAN
BatteryDiagHasMagic (IN CONST UINT8 Slot[BATTERY_DIAG_SLOT_SIZE]);

/* Reads both slots and classifies them. Accepts only blank slots or fully
 * valid own slots; any other data makes Ready FALSE so writes are refused. */
BOOLEAN
BatteryDiagInit (
  OUT BATTERY_DIAG_STATE *State,
  IN CONST BATTERY_DIAG_IO *Io
);

/* Writes the next event to the older slot, flushes and reads it back,
 * verifying CRC and Sequence before returning TRUE. Sequence is
 * max(valid)+1. Returns FALSE (and stops further writes) on any failure. */
BOOLEAN
BatteryDiagRecord (
  IN OUT BATTERY_DIAG_STATE *State,
  IN UINT32                 Stage,
  IN UINT64                 Revision,
  IN UINT64                 Result,
  IN UINT32                 Detail
);

/* Writes a version 2 event with the complete native 28-byte status. */
BOOLEAN
BatteryDiagRecordNative (
  IN OUT BATTERY_DIAG_STATE *State,
  IN UINT32                 Stage,
  IN UINT64                 Revision,
  IN UINT64                 Result,
  IN CONST UINT32           Native[BATTERY_DIAG_NATIVE_VALUES]
);

/* Reads/parses one slot without changing State. */
BOOLEAN
BatteryDiagReadSlot (
  IN CONST BATTERY_DIAG_STATE *State,
  IN UINT32                   Slot,
  OUT BOOLEAN                 *Valid,
  OUT BOOLEAN                 *Blank,
  OUT BATTERY_DIAG_EVENT      *Event
);

#endif /* __CORE_BATTERY_DIAG_H__ */
