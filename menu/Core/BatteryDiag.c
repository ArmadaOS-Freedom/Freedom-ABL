/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026-present Open Handheld Collective
 *   https://github.com/OpenHandheldCollective
 */

/**
  BatteryDiag - pure two-slot diagnostic state machine, explicit
  little-endian encoding and CRC validation. Storage binding is in
  Efi/BatteryDiagStore.c.
*/

#include "Core/BatteryDiag.h"

#include "Base/Buffer.h"
#include "Base/Memory.h"

#define OFF_MAGIC    0
#define OFF_VERSION  8
#define OFF_SIZE     10
#define OFF_CRC      12
#define OFF_SEQUENCE 16
#define OFF_STAGE    24
#define OFF_DETAIL   28
#define OFF_REVISION 32
#define OFF_RESULT   40

_Static_assert (OFF_CRC + 4 == 16, "battery diag header");
_Static_assert (OFF_SEQUENCE == 16, "battery diag sequence");
_Static_assert (OFF_STAGE == 24, "battery diag stage");
_Static_assert (OFF_DETAIL == 28, "battery diag detail");
_Static_assert (OFF_REVISION == 32, "battery diag revision");
_Static_assert (OFF_RESULT == 40, "battery diag result");
_Static_assert (OFF_RESULT + 8 == BATTERY_DIAG_SLOT_FIXED, "battery diag fixed");

STATIC UINT32
SlotCrc (
  IN CONST UINT8 Slot[BATTERY_DIAG_SLOT_SIZE]
)
{
  return CalculateCrc32 (
    Slot + OFF_SEQUENCE,
    BATTERY_DIAG_SLOT_SIZE - OFF_SEQUENCE
  );
}

VOID
BatteryDiagEncodeSlot (
  OUT UINT8                    Slot[BATTERY_DIAG_SLOT_SIZE],
  IN CONST BATTERY_DIAG_EVENT *Event
)
{
  ZeroMem (Slot, BATTERY_DIAG_SLOT_SIZE);
  CopyMem (Slot + OFF_MAGIC, BATTERY_DIAG_MAGIC, BATTERY_DIAG_MAGIC_LEN);
  WriteLe16 (Slot + OFF_VERSION, BATTERY_DIAG_VERSION);
  WriteLe16 (Slot + OFF_SIZE, BATTERY_DIAG_SLOT_SIZE);
  WriteLe64 (Slot + OFF_SEQUENCE, Event->Sequence);
  WriteLe32 (Slot + OFF_STAGE, Event->Stage);
  WriteLe32 (Slot + OFF_DETAIL, Event->Detail);
  WriteLe64 (Slot + OFF_REVISION, Event->Revision);
  WriteLe64 (Slot + OFF_RESULT, Event->Result);
  WriteLe32 (Slot + OFF_CRC, SlotCrc (Slot));
}

VOID
BatteryDiagEncodeNativeSlot (
  OUT UINT8                    Slot[BATTERY_DIAG_SLOT_SIZE],
  IN CONST BATTERY_DIAG_EVENT *Event,
  IN CONST UINT32              Native[BATTERY_DIAG_NATIVE_VALUES]
)
{
  BatteryDiagEncodeSlot (Slot, Event);
  WriteLe16 (Slot + OFF_VERSION, BATTERY_DIAG_VERSION_V2);
  for (UINTN Index = 0; Index < BATTERY_DIAG_NATIVE_VALUES; Index++) {
    WriteLe32 (Slot + BATTERY_DIAG_OFF_NATIVE + Index * sizeof (UINT32),
               Native[Index]);
  }
  WriteLe32 (Slot + OFF_CRC, SlotCrc (Slot));
}

BOOLEAN
BatteryDiagSlotBlank (
  IN CONST UINT8 Slot[BATTERY_DIAG_SLOT_SIZE]
)
{
  BOOLEAN AllZero = TRUE;
  BOOLEAN AllFF   = TRUE;

  for (UINTN Index = 0; Index < BATTERY_DIAG_SLOT_SIZE; Index++) {
    if (Slot[Index] != 0x00) {
      AllZero = FALSE;
    }
    if (Slot[Index] != 0xFF) {
      AllFF = FALSE;
    }
  }
  return AllZero || AllFF;
}

BOOLEAN
BatteryDiagHasMagic (
  IN CONST UINT8 Slot[BATTERY_DIAG_SLOT_SIZE]
)
{
  return CompareMem (Slot + OFF_MAGIC, BATTERY_DIAG_MAGIC,
                     BATTERY_DIAG_MAGIC_LEN) == 0;
}

BOOLEAN
BatteryDiagParseSlot (
  IN CONST UINT8           Slot[BATTERY_DIAG_SLOT_SIZE],
  OUT BATTERY_DIAG_EVENT  *Event
)
{
  UINT32 Crc;
  UINT16 Version;
  UINTN  Fixed;

  Version = ReadLe16 (Slot + OFF_VERSION);
  if (Version == BATTERY_DIAG_VERSION) {
    Fixed = BATTERY_DIAG_SLOT_FIXED;
  } else if (Version == BATTERY_DIAG_VERSION_V2) {
    Fixed = BATTERY_DIAG_SLOT_FIXED_V2;
  } else {
    return FALSE;
  }
  if (!BatteryDiagHasMagic (Slot) ||
      ReadLe16 (Slot + OFF_SIZE) != BATTERY_DIAG_SLOT_SIZE) {
    return FALSE;
  }
  Crc = ReadLe32 (Slot + OFF_CRC);
  if (Crc != SlotCrc (Slot)) {
    return FALSE;
  }
  for (UINTN Index = Fixed; Index < BATTERY_DIAG_SLOT_SIZE; Index++) {
    if (Slot[Index] != 0) {
      return FALSE;
    }
  }
  ZeroMem (Event, sizeof (*Event));
  Event->Sequence = ReadLe64 (Slot + OFF_SEQUENCE);
  Event->Stage    = ReadLe32 (Slot + OFF_STAGE);
  Event->Detail   = ReadLe32 (Slot + OFF_DETAIL);
  Event->Revision = ReadLe64 (Slot + OFF_REVISION);
  Event->Result   = ReadLe64 (Slot + OFF_RESULT);
  Event->Version  = Version;
  if (Version == BATTERY_DIAG_VERSION_V2) {
    for (UINTN Index = 0; Index < BATTERY_DIAG_NATIVE_VALUES; Index++) {
      Event->Native[Index] = ReadLe32 (
        Slot + BATTERY_DIAG_OFF_NATIVE + Index * sizeof (UINT32)
      );
    }
  }
  return TRUE;
}

BOOLEAN
BatteryDiagReadSlot (
  IN CONST BATTERY_DIAG_STATE *State,
  IN UINT32                   Slot,
  OUT BOOLEAN                 *Valid,
  OUT BOOLEAN                 *Blank,
  OUT BATTERY_DIAG_EVENT      *Event
)
{
  BATTERY_DIAG_STATE *Mutable = (BATTERY_DIAG_STATE *)State;
  BATTERY_DIAG_EVENT  Parsed  = {0};

  *Valid = FALSE;
  *Blank = FALSE;
  if (State->Io.ReadSlot == NULL || Slot >= BATTERY_DIAG_SLOT_COUNT) {
    return FALSE;
  }
  if (State->Io.ReadSlot (State->Io.Context, Slot, Mutable->Scratch) != 0) {
    return FALSE;
  }
  *Blank = BatteryDiagSlotBlank (State->Scratch);
  if (*Blank) {
    return TRUE;
  }
  *Valid = BatteryDiagParseSlot (State->Scratch, &Parsed);
  if (*Valid && Event != NULL) {
    *Event = Parsed;
  }
  return TRUE;
}

BOOLEAN
BatteryDiagInit (
  OUT BATTERY_DIAG_STATE   *State,
  IN CONST BATTERY_DIAG_IO *Io
)
{
  if (State == NULL || Io == NULL ||
      Io->ReadSlot == NULL || Io->WriteSlot == NULL || Io->Flush == NULL) {
    return FALSE;
  }
  ZeroMem (State, sizeof (*State));
  State->Io = *Io;
  for (UINT32 Slot = 0; Slot < BATTERY_DIAG_SLOT_COUNT; Slot++) {
    BATTERY_DIAG_EVENT Event = {0};

    if (State->Io.ReadSlot (State->Io.Context, Slot, State->Scratch) != 0) {
      State->Initialized = TRUE;
      State->Ready       = FALSE;
      return FALSE;
    }
    State->Blank[Slot] = BatteryDiagSlotBlank (State->Scratch);
    if (State->Blank[Slot]) {
      State->Valid[Slot] = FALSE;
      continue;
    }
    if (!BatteryDiagParseSlot (State->Scratch, &Event)) {
      /* Foreign or damaged data: refuse all writes. */
      State->Initialized = TRUE;
      State->Ready       = FALSE;
      return FALSE;
    }
    State->Valid[Slot]    = TRUE;
    State->Sequence[Slot] = Event.Sequence;
    if (!State->HasEvent || Event.Sequence > State->MaxSequence) {
      State->HasEvent    = TRUE;
      State->MaxSequence = Event.Sequence;
      State->LastEvent   = Event;
    }
  }
  State->Initialized = TRUE;
  State->Ready       = TRUE;
  return TRUE;
}

STATIC UINT32
OlderSlot (
  IN CONST BATTERY_DIAG_STATE *State
)
{
  BOOLEAN HasA = State->Valid[0];
  BOOLEAN HasB = State->Valid[1];

  if (!HasA && !HasB) {
    return BATTERY_DIAG_SLOT_OLDER;
  }
  if (!HasA) {
    return BATTERY_DIAG_SLOT_OLDER;
  }
  if (!HasB) {
    return BATTERY_DIAG_SLOT_NEWER;
  }
  /* Both valid: replace the one with the smaller sequence. */
  if (State->Sequence[0] <= State->Sequence[1]) {
    return BATTERY_DIAG_SLOT_OLDER;
  }
  return BATTERY_DIAG_SLOT_NEWER;
}

STATIC BOOLEAN
RecordEvent (
  IN OUT BATTERY_DIAG_STATE *State,
  IN UINT32                 Stage,
  IN UINT64                 Revision,
  IN UINT64                 Result,
  IN UINT32                 Detail,
  IN CONST UINT32           *Native
)
{
  BATTERY_DIAG_EVENT Event;
  BATTERY_DIAG_EVENT RoundTrip = {0};
  UINT32             Slot;
  UINT64             Sequence;

  if (State == NULL || !State->Initialized || !State->Ready) {
    return FALSE;
  }
  Sequence = State->MaxSequence;
  if (Sequence == MAX_UINT64) {
    State->Ready = FALSE;
    return FALSE;
  }
  ZeroMem (&Event, sizeof (Event));
  Event.Sequence = Sequence + 1;
  Event.Stage    = Stage;
  Event.Detail   = Detail;
  Event.Revision = Revision;
  Event.Result   = Result;
  Event.Version  = (Native == NULL) ? BATTERY_DIAG_VERSION : BATTERY_DIAG_VERSION_V2;
  if (Native != NULL) {
    CopyMem (Event.Native, Native, sizeof (Event.Native));
  }
  Slot           = OlderSlot (State);

  if (Native == NULL) {
    BatteryDiagEncodeSlot (State->Scratch, &Event);
  } else {
    BatteryDiagEncodeNativeSlot (State->Scratch, &Event, Native);
  }
  if (State->Io.WriteSlot (State->Io.Context, Slot, State->Scratch) != 0) {
    State->Ready = FALSE;
    return FALSE;
  }
  if (State->Io.Flush (State->Io.Context) != 0) {
    State->Ready = FALSE;
    return FALSE;
  }
  if (State->Io.ReadSlot (State->Io.Context, Slot, State->Scratch) != 0) {
    State->Ready = FALSE;
    return FALSE;
  }
  if (!BatteryDiagParseSlot (State->Scratch, &RoundTrip) ||
      RoundTrip.Sequence != Event.Sequence ||
      RoundTrip.Stage != Event.Stage ||
      RoundTrip.Detail != Event.Detail ||
      RoundTrip.Revision != Event.Revision ||
      RoundTrip.Result != Event.Result ||
      RoundTrip.Version != Event.Version ||
      (Native != NULL && CompareMem (RoundTrip.Native, Native,
                                     sizeof (Event.Native)) != 0)) {
    State->Ready = FALSE;
    return FALSE;
  }
  State->Valid[Slot]    = TRUE;
  State->Blank[Slot]    = FALSE;
  State->Sequence[Slot] = Event.Sequence;
  State->MaxSequence    = Event.Sequence;
  State->HasEvent       = TRUE;
  State->LastEvent      = Event;
  return TRUE;
}

BOOLEAN
BatteryDiagRecord (
  IN OUT BATTERY_DIAG_STATE *State,
  IN UINT32                 Stage,
  IN UINT64                 Revision,
  IN UINT64                 Result,
  IN UINT32                 Detail
)
{
  return RecordEvent (State, Stage, Revision, Result, Detail, NULL);
}

BOOLEAN
BatteryDiagRecordNative (
  IN OUT BATTERY_DIAG_STATE *State,
  IN UINT32                 Stage,
  IN UINT64                 Revision,
  IN UINT64                 Result,
  IN CONST UINT32           Native[BATTERY_DIAG_NATIVE_VALUES]
)
{
  if (Native == NULL) {
    return FALSE;
  }
  return RecordEvent (State, Stage, Revision, Result, 0, Native);
}
