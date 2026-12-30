/* SPDX-License-Identifier: GPL-3.0-or-later WITH GPL-3.0-linking-source-exception */
/* Copyright (C) 2026-present Open Handheld Collective
 *   https://github.com/OpenHandheldCollective
 */

/*
 * OpenAblBatteryHost - the host-side battery query sequence shared by
 * OpenAblMenu.c and the host tests.
 *
 * It owns the failure ordering that matters for diagnostics:
 *   - HOST_LOCATE_BEFORE Trace failure returns the Trace error and never
 *     calls Locate;
 *   - LocateProtocol's raw error is preserved even when the AFTER Trace
 *     also fails;
 *   - a failing AFTER Trace stops before any protocol/method access;
 *   - missing protocol is traced as HOST_PROTOCOL_MISSING.
 */

#ifndef __OPENABL_BATTERY_HOST_H__
#define __OPENABL_BATTERY_HOST_H__

#include <Uefi/UefiBaseType.h>
#include <Protocol/OpenAblMenuHost.h>
#include "OpenAblBattery.h"

typedef EFI_STATUS (EFIAPI *OPENABL_BATTERY_HOST_LOCATE) (
  IN  VOID *Context,
  OUT VOID **Protocol
);

typedef EFI_STATUS (EFIAPI *OPENABL_BATTERY_HOST_READ) (
  IN  VOID                         *Protocol,
  OUT OPENABL_MENU_BATTERY_STATUS  *Status
);

STATIC inline EFI_STATUS EFIAPI
OpenAblHostGetBattery (
  IN  OPENABL_MENU_BATTERY_STATUS     *Status,
  IN  OPENABL_BATTERY_HOST_LOCATE      Locate,
  IN  VOID                            *LocateContext,
  IN  OPENABL_BATTERY_HOST_READ        Read
)
{
  VOID       *Protocol = NULL;
  EFI_STATUS LocateResult;
  EFI_STATUS TraceResult;

  if (Status == NULL) {
    return EFI_UNSUPPORTED;
  }
  TraceResult = OpenAblBatteryTrace (
    Status, OPENABL_MENU_BATTERY_STAGE_HOST_LOCATE_BEFORE, 0, EFI_SUCCESS, 0
  );
  if (EFI_ERROR (TraceResult)) {
    return TraceResult;
  }
  LocateResult = Locate (LocateContext, &Protocol);
  TraceResult = OpenAblBatteryTrace (
    Status, OPENABL_MENU_BATTERY_STAGE_HOST_LOCATE_AFTER, 0, LocateResult,
    (UINT32)(EFI_ERROR (LocateResult)
               ? OPENABL_MENU_BATTERY_DETAIL_REJECT_LOCATE
               : (Protocol != NULL ? 1u : 0u))
  );
  if (EFI_ERROR (LocateResult)) {
    /* Raw host/firmware error wins even if AFTER Trace also failed. */
    if (EFI_ERROR (TraceResult)) {
      return LocateResult;
    }
    return LocateResult;
  }
  if (EFI_ERROR (TraceResult)) {
    return TraceResult;
  }
  if (Protocol == NULL) {
    TraceResult = OpenAblBatteryTrace (
      Status, OPENABL_MENU_BATTERY_STAGE_HOST_PROTOCOL_MISSING, 0,
      EFI_UNSUPPORTED, OPENABL_MENU_BATTERY_DETAIL_REJECT_PROTOCOL_MISSING
    );
    return EFI_ERROR (TraceResult) ? TraceResult : EFI_UNSUPPORTED;
  }
  return Read (Protocol, Status);
}

#endif /* __OPENABL_BATTERY_HOST_H__ */
