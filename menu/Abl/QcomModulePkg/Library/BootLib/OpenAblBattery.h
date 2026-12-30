/* SPDX-License-Identifier: GPL-3.0-or-later WITH GPL-3.0-linking-source-exception */
/* Copyright (C) 2026-present Open Handheld Collective
 *   https://github.com/OpenHandheldCollective
 */

/*
 * OpenAblBattery - reads the first battery through the PMIC GLINK protocol.
 *
 * Only the checked protocol layouts are touched: exactly 0x10001, 0x10007,
 * 0x1000B and 0x1000C. The adapter is header-only so the host tests can run
 * the same code the ABL runs.
 */

#ifndef __OPENABL_BATTERY_H__
#define __OPENABL_BATTERY_H__

#include <Uefi/UefiBaseType.h>
#include <Protocol/OpenAblMenuHost.h>
#ifdef MDE_CPU_AARCH64
#include <Library/DebugLib.h>
#endif

#ifndef offsetof
#define offsetof(TYPE, MEMBER) __builtin_offsetof (TYPE, MEMBER)
#endif

#define OPENABL_BATTERY_REVISION_V1 0x10001ULL
#define OPENABL_BATTERY_REVISION_V7 0x10007ULL
#define OPENABL_BATTERY_REVISION_V1000B 0x1000BULL
#define OPENABL_BATTERY_REVISION_V1000C 0x1000CULL
#define OPENABL_BATTERY_COUNT_ATTEMPTS 3u
#define OPENABL_BATTERY_QBG_MAX_WORDS 612u

typedef struct {
  UINT32 StateOfCharge;
  INT32  ChargeCurrent;
  INT32  BatteryVoltage;
  INT32  BatteryTemperature;
  UINT32 PowerState;
  UINT32 ChargingSource;
  UINT32 StateOfChargeCentiPct;
} OPENABL_BATTERY_NATIVE_STATUS;

typedef struct {
  UINT8 IsPMICChannelOpen;
} OPENABL_BATTERY_LINK_STATUS;

typedef EFI_STATUS (EFIAPI *OPENABL_BATTERY_GET_COUNT) (
  OUT UINT32 *Count
);

typedef EFI_STATUS (EFIAPI *OPENABL_BATTERY_GET_STATUS) (
  IN UINT32 Index,
  OUT OPENABL_BATTERY_NATIVE_STATUS *Out
);

typedef EFI_STATUS (EFIAPI *OPENABL_BATTERY_CONNECT) (VOID);
typedef EFI_STATUS (EFIAPI *OPENABL_BATTERY_DISCONNECT) (VOID);

typedef EFI_STATUS (EFIAPI *OPENABL_BATTERY_LINK) (
  OUT OPENABL_BATTERY_LINK_STATUS *Out
);

typedef EFI_STATUS (EFIAPI *OPENABL_BATTERY_GET_QBG_DUMP) (
  OUT UINT32 *Count,
  OUT UINT32 *Data,
  IN  UINT32 Cell,
  IN  UINT8  Selection
);

typedef struct _OPENABL_BATTERY_V1 {
  UINT64                       Revision;
  VOID                         *UCSIReadBuffer;
  VOID                         *UCSIWriteBuffer;
  OPENABL_BATTERY_GET_COUNT    GetBatteryCount;
  OPENABL_BATTERY_GET_STATUS   GetBatteryStatus;
  VOID                         *IsBatteryPresent;
  OPENABL_BATTERY_CONNECT      Connect;
  OPENABL_BATTERY_LINK         LinkStatus;
} OPENABL_BATTERY_V1;

typedef struct _OPENABL_BATTERY_V7 {
  UINT64                       Revision;
  VOID                         *UCSIReadBuffer;
  VOID                         *UCSIWriteBuffer;
  VOID                         *USBCReadBuffer;
  VOID                         *USBCWriteBuffer;
  OPENABL_BATTERY_GET_COUNT    GetBatteryCount;
  OPENABL_BATTERY_GET_STATUS   GetBatteryStatus;
  VOID                         *IsBatteryPresent;
  OPENABL_BATTERY_CONNECT      Connect;
  OPENABL_BATTERY_LINK         LinkStatus;
  OPENABL_BATTERY_CONNECT      CpdlogConnect;
  OPENABL_BATTERY_LINK         CpdlogLinkStatus;
  VOID                         *CpdlogSetProperties;
  VOID                         *CpdlogGetBuffer;
  OPENABL_BATTERY_GET_QBG_DUMP CpdlogGetQbgDump;
  VOID                         *GetBatteryStatusExt;
  OPENABL_BATTERY_DISCONNECT   Disconnect;
} OPENABL_BATTERY_V7;

_Static_assert (offsetof (OPENABL_BATTERY_V1, GetBatteryCount) == 0x18,
                "V1 battery count offset");
_Static_assert (offsetof (OPENABL_BATTERY_V1, GetBatteryStatus) == 0x20,
                "V1 battery status offset");
_Static_assert (offsetof (OPENABL_BATTERY_V1, Connect) == 0x30,
                "V1 connect offset");
_Static_assert (offsetof (OPENABL_BATTERY_V7, GetBatteryCount) == 0x28,
                "V7 battery count offset");
_Static_assert (offsetof (OPENABL_BATTERY_V7, GetBatteryStatus) == 0x30,
                "V7 battery status offset");
_Static_assert (offsetof (OPENABL_BATTERY_V7, Connect) == 0x40,
                "V7 connect offset");
_Static_assert (offsetof (OPENABL_BATTERY_V7, LinkStatus) == 0x48,
                "V7 link offset");
_Static_assert (offsetof (OPENABL_BATTERY_V7, CpdlogConnect) == 0x50,
                "V7 CPD log connect offset");
_Static_assert (offsetof (OPENABL_BATTERY_V7, CpdlogLinkStatus) == 0x58,
                "V7 CPD log link offset");
_Static_assert (offsetof (OPENABL_BATTERY_V7, CpdlogGetQbgDump) == 0x70,
                "V7 QBG dump offset");
_Static_assert (offsetof (OPENABL_BATTERY_V7, Disconnect) == 0x80,
                "V7 disconnect offset");
_Static_assert (sizeof (OPENABL_BATTERY_NATIVE_STATUS) == 28,
                "native battery status size");
_Static_assert (sizeof (OPENABL_BATTERY_LINK_STATUS) == 1,
                "link status size");

/* Public read-only QBG diagnostic path. The provider writes at most the
 * protocol's 612-word response buffer; callers supply that full capacity. */
STATIC inline EFI_STATUS EFIAPI
OpenAblBatteryReadQbg (
  IN  VOID   *Protocol,
  OUT UINT32 *Count,
  OUT UINT32 *Data
)
{
  OPENABL_BATTERY_V7 *V7 = (OPENABL_BATTERY_V7 *)Protocol;
  OPENABL_BATTERY_LINK_STATUS Link = {0};
  EFI_STATUS Result;

  if ((Protocol == NULL) || (Count == NULL) || (Data == NULL)) {
    return EFI_INVALID_PARAMETER;
  }
  *Count = 0;
  if (V7->Revision != OPENABL_BATTERY_REVISION_V1000C) {
    return EFI_UNSUPPORTED;
  }
  if ((V7->CpdlogConnect == NULL) || (V7->CpdlogLinkStatus == NULL) ||
      (V7->CpdlogGetQbgDump == NULL)) {
    return EFI_UNSUPPORTED;
  }
  Result = V7->CpdlogConnect ();
  if (EFI_ERROR (Result)) {
    return Result;
  }
  Result = V7->CpdlogLinkStatus (&Link);
  if (EFI_ERROR (Result)) {
    return Result;
  }
  if (!Link.IsPMICChannelOpen) {
    return EFI_NOT_READY;
  }
  return V7->CpdlogGetQbgDump (Count, Data, 0, 2);
}

STATIC inline VOID
OpenAblBatteryQbgDebug (
  IN UINT32        Count,
  IN CONST UINT32 *Data
)
{
#ifdef MDE_CPU_AARCH64
  UINTN Words = Count < OPENABL_BATTERY_QBG_MAX_WORDS
                  ? Count : OPENABL_BATTERY_QBG_MAX_WORDS;

  for (UINTN Index = 0; Index < Words; Index += 8) {
    UINT32 V[8] = {0};
    for (UINTN Item = 0; Item != 8 && Index + Item < Words; Item++) {
      V[Item] = Data[Index + Item];
    }
    DEBUG ((EFI_D_ERROR,
      "OpenABL QBG %03u: %08x %08x %08x %08x %08x %08x %08x %08x\n",
      (UINT32)Index, V[0], V[1], V[2], V[3], V[4], V[5], V[6], V[7]));
  }
#else
  (VOID)Count;
  (VOID)Data;
#endif
}

STATIC inline EFI_STATUS EFIAPI
OpenAblBatteryTrace (
  IN  OPENABL_MENU_BATTERY_STATUS *Status,
  IN  UINT32                        Stage,
  IN  UINT64                        Revision,
  IN  EFI_STATUS                    Result,
  IN  UINT32                        Detail
)
{
  if (Status->Trace == NULL) {
    return EFI_SUCCESS;
  }
  return Status->Trace (Status->Context, Stage, Revision, Result, Detail);
}

STATIC inline EFI_STATUS EFIAPI
OpenAblBatteryNativeTrace (
  IN  OPENABL_MENU_BATTERY_STATUS *Status,
  IN  UINT32                        Stage,
  IN  UINT64                        Revision,
  IN  EFI_STATUS                    Result,
  IN  CONST OPENABL_BATTERY_NATIVE_STATUS *Native
)
{
  if (Status->NativeTrace == NULL) {
    return EFI_SUCCESS;
  }
  return Status->NativeTrace (
    Status->NativeTraceContext, Stage, Revision, Result,
    (CONST UINT32 *)Native
  );
}

STATIC inline EFI_STATUS EFIAPI
OpenAblBatteryRead (
  IN  VOID                         *Protocol,
  OUT OPENABL_MENU_BATTERY_STATUS  *Status
)
{
  OPENABL_BATTERY_GET_COUNT      GetBatteryCount;
  OPENABL_BATTERY_GET_STATUS     GetBatteryStatus;
  OPENABL_BATTERY_CONNECT        Connect;
  OPENABL_BATTERY_LINK           LinkStatus;
  OPENABL_BATTERY_NATIVE_STATUS  Native = {0};
  OPENABL_BATTERY_LINK_STATUS    Link = {0};
  EFI_STATUS                     Result;
  EFI_STATUS                     TraceResult;
  UINT64                         Revision;
  UINT32                         BatteryCount = 0;
  UINT32                         CountCalls = 0;

  if ((Protocol == NULL) || (Status == NULL)) {
    return EFI_UNSUPPORTED;
  }
  Revision = ((OPENABL_BATTERY_V1 *)Protocol)->Revision;
  TraceResult = OpenAblBatteryTrace (
    Status, OPENABL_MENU_BATTERY_STAGE_REVISION_READ, Revision, EFI_SUCCESS,
    0
  );
  if (EFI_ERROR (TraceResult)) {
    return TraceResult;
  }
  if (Revision == OPENABL_BATTERY_REVISION_V1) {
    OPENABL_BATTERY_V1 *V1 = (OPENABL_BATTERY_V1 *)Protocol;

    GetBatteryCount = V1->GetBatteryCount;
    GetBatteryStatus = V1->GetBatteryStatus;
    Connect = V1->Connect;
    LinkStatus = V1->LinkStatus;
  } else if (Revision == OPENABL_BATTERY_REVISION_V7 ||
             Revision == OPENABL_BATTERY_REVISION_V1000B ||
             Revision == OPENABL_BATTERY_REVISION_V1000C) {
    OPENABL_BATTERY_V7 *V7 = (OPENABL_BATTERY_V7 *)Protocol;

    GetBatteryCount = V7->GetBatteryCount;
    GetBatteryStatus = V7->GetBatteryStatus;
    Connect = V7->Connect;
    LinkStatus = V7->LinkStatus;
  } else {
    TraceResult = OpenAblBatteryTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_REVISION_UNKNOWN, Revision,
      EFI_UNSUPPORTED, 0
    );
    return EFI_ERROR (TraceResult) ? TraceResult : EFI_UNSUPPORTED;
  }
  if ((GetBatteryCount == NULL) || (GetBatteryStatus == NULL) ||
      (Connect == NULL) || (LinkStatus == NULL)) {
    TraceResult = OpenAblBatteryTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_METHOD_NULL, Revision,
      EFI_UNSUPPORTED, 0
    );
    return EFI_ERROR (TraceResult) ? TraceResult : EFI_UNSUPPORTED;
  }

  TraceResult = OpenAblBatteryTrace (
    Status, OPENABL_MENU_BATTERY_STAGE_CONNECT_BEFORE, Revision, EFI_SUCCESS,
    0
  );
  if (EFI_ERROR (TraceResult)) {
    return TraceResult;
  }
  Result = Connect ();
  TraceResult = OpenAblBatteryTrace (
    Status, OPENABL_MENU_BATTERY_STAGE_CONNECT_AFTER, Revision, Result, 0
  );
  if (EFI_ERROR (Result)) {
    /* Firmware error wins even when the AFTER Trace also failed. */
    return Result;
  }
  if (EFI_ERROR (TraceResult)) {
    return TraceResult;
  }

  Link.IsPMICChannelOpen = FALSE;
  TraceResult = OpenAblBatteryTrace (
    Status, OPENABL_MENU_BATTERY_STAGE_LINK_BEFORE, Revision, EFI_SUCCESS, 0
  );
  if (EFI_ERROR (TraceResult)) {
    return TraceResult;
  }
  Result = LinkStatus (&Link);
  TraceResult = OpenAblBatteryTrace (
    Status, OPENABL_MENU_BATTERY_STAGE_LINK_AFTER, Revision, Result,
    Link.IsPMICChannelOpen ? 1u : 0u
  );
  if (EFI_ERROR (Result)) {
    /* Firmware error wins even when the AFTER Trace also failed. */
    return Result;
  }
  if (EFI_ERROR (TraceResult)) {
    return TraceResult;
  }
  if (!Link.IsPMICChannelOpen) {
    TraceResult = OpenAblBatteryTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_CHANNEL_CLOSED, Revision,
      EFI_NOT_READY, 0
    );
    return EFI_ERROR (TraceResult) ? TraceResult : EFI_NOT_READY;
  }

  /* A freshly opened channel can reject its first request. Complete a real
   * public-method round trip before GetBatteryStatus performs the one-shot
   * battery-info request that establishes the SOC denominator. */
  for (CountCalls = 0; CountCalls != OPENABL_BATTERY_COUNT_ATTEMPTS;
       CountCalls++) {
    BatteryCount = 0;
    Result = GetBatteryCount (&BatteryCount);
    if (!EFI_ERROR (Result)) {
      CountCalls++;
      break;
    }
  }
  if ((CountCalls > 1) || EFI_ERROR (Result)) {
    TraceResult = OpenAblBatteryTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_COUNT_AFTER, Revision, Result,
      CountCalls
    );
    if (EFI_ERROR (Result)) {
      return Result;
    }
    if (EFI_ERROR (TraceResult)) {
      return TraceResult;
    }
  }

  TraceResult = OpenAblBatteryTrace (
    Status, OPENABL_MENU_BATTERY_STAGE_STATUS_BEFORE, Revision, EFI_SUCCESS,
    0
  );
  if (EFI_ERROR (TraceResult)) {
    return TraceResult;
  }
  Result = GetBatteryStatus (0, &Native);
  TraceResult = OpenAblBatteryTrace (
    Status, OPENABL_MENU_BATTERY_STAGE_STATUS_AFTER, Revision, Result,
    EFI_ERROR (Result) ? 0u : Native.StateOfCharge
  );
  if (EFI_ERROR (Result)) {
    /* Firmware error wins even when the AFTER Trace also failed. */
    return Result;
  }
  if (EFI_ERROR (TraceResult)) {
    return TraceResult;
  }
  if ((Native.StateOfCharge > 100) && (Status->NativeTrace != NULL)) {
    /* Only an invalid first SOC permits one bounded public-method reread.
     * Both complete native snapshots are persisted before the result is used. */
    TraceResult = OpenAblBatteryNativeTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_NATIVE_SNAPSHOT_FIRST, Revision,
      Result, &Native
    );
    if (EFI_ERROR (TraceResult)) {
      return TraceResult;
    }
    {
      UINT32 QbgData[OPENABL_BATTERY_QBG_MAX_WORDS] = {0};
      UINT32 QbgCount = 0;

      Result = OpenAblBatteryReadQbg (Protocol, &QbgCount, QbgData);
      if (Result != EFI_UNSUPPORTED) {
        TraceResult = OpenAblBatteryTrace (
          Status, OPENABL_MENU_BATTERY_STAGE_QBG_AFTER, Revision, Result,
          QbgCount
        );
        if (EFI_ERROR (TraceResult)) {
          return TraceResult;
        }
        if (!EFI_ERROR (Result)) {
          OpenAblBatteryQbgDebug (QbgCount, QbgData);
        }
      }
      Native = (OPENABL_BATTERY_NATIVE_STATUS){0};
      Result = GetBatteryStatus (0, &Native);
      TraceResult = OpenAblBatteryNativeTrace (
        Status, OPENABL_MENU_BATTERY_STAGE_NATIVE_SNAPSHOT_SECOND, Revision,
        Result, &Native
      );
      if (EFI_ERROR (Result)) {
        return Result;
      }
      if (EFI_ERROR (TraceResult)) {
        return TraceResult;
      }
      if (Native.StateOfCharge > 100) {
        return EFI_PROTOCOL_ERROR;
      }
    }
  } else if (Native.StateOfCharge > 100) {
    /* Compatibility for hosts without version 2 native snapshots. */
    TraceResult = OpenAblBatteryTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_NATIVE_CURRENT_VOLTAGE, Revision,
      (UINT64)(UINT32)Native.ChargeCurrent |
        ((UINT64)(UINT32)Native.BatteryVoltage << 32),
      Native.StateOfCharge
    );
    if (EFI_ERROR (TraceResult)) {
      return TraceResult;
    }
    TraceResult = OpenAblBatteryTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_NATIVE_TEMP_CENTI, Revision,
      (UINT64)(UINT32)Native.BatteryTemperature,
      Native.StateOfChargeCentiPct
    );
    if (EFI_ERROR (TraceResult)) {
      return TraceResult;
    }
    TraceResult = OpenAblBatteryTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_NATIVE_CHARGING_SOURCE, Revision,
      (UINT64)Native.PowerState, Native.ChargingSource
    );
    if (EFI_ERROR (TraceResult)) {
      return TraceResult;
    }
    TraceResult = OpenAblBatteryTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_SOC_RANGE, Revision,
      EFI_PROTOCOL_ERROR, Native.StateOfCharge
    );
    return EFI_ERROR (TraceResult) ? TraceResult : EFI_PROTOCOL_ERROR;
  }

  Status->StateOfCharge = Native.StateOfCharge;
  Status->ChargeCurrent = Native.ChargeCurrent;
  Status->BatteryVoltage = Native.BatteryVoltage;
  Status->BatteryTemperature = Native.BatteryTemperature;
  Status->PowerState = Native.PowerState;
  Status->ChargingSource = Native.ChargingSource;
  return EFI_SUCCESS;
}

#endif /* __OPENABL_BATTERY_H__ */
