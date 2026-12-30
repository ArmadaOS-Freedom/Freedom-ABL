/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026-present Open Handheld Collective
 *   https://github.com/OpenHandheldCollective
 */

/**
  MenuHost - the interface between the ABL and the menu it embeds.
*/

#include "Efi/MenuHost.h"

#include "Base/Memory.h"
#include "Base/Text.h"
#include "Core/Settings.h"
#include "Core/BatteryDiag.h"
#include "Efi/Abl.h"
#include "Efi/BatteryDiagStore.h"
#include "Efi/UsbHost.h"

BOOLEAN gMenuHostChargerBoot;

/* Battery diagnostic events are persisted in the two misc 4 KiB slots by
 * Core/BatteryDiag + Efi/BatteryDiagStore, never in OABLVARS. */
STATIC EFI_STATUS EFIAPI
MenuHostBatteryTrace (
  IN VOID       *Context,
  IN UINT32     Stage,
  IN UINT64     Revision,
  IN EFI_STATUS Result,
  IN UINT32     Detail
)
{
  (VOID)Context;
  return BatteryDiagStoreRecord (
           Stage, Revision, (UINT64)Result, Detail
         )
           ? EFI_SUCCESS
           : EFI_DEVICE_ERROR;
}

STATIC EFI_STATUS EFIAPI
MenuHostBatteryNativeTrace (
  IN VOID         *Context,
  IN UINT32       Stage,
  IN UINT64       Revision,
  IN EFI_STATUS   Result,
  IN CONST UINT32 *Native
)
{
  (VOID)Context;
  return BatteryDiagStoreRecordNative (
           Stage, Revision, (UINT64)Result, Native
         )
           ? EFI_SUCCESS
           : EFI_DEVICE_ERROR;
}

CONST CHAR8 *
MenuHostActionName (IN UINT32 Action)
{
  switch (Action) {
  case OPENABL_MENU_ACTION_START:
    return "START";
  case OPENABL_MENU_ACTION_RESTART_BOOTLOADER:
    return "RESTART_BOOTLOADER";
  case OPENABL_MENU_ACTION_RECOVERY:
    return "RECOVERY";
  case OPENABL_MENU_ACTION_EMERGENCY:
    return "EMERGENCY";
  case OPENABL_MENU_ACTION_POWER_OFF:
    return "POWER_OFF";
  case OPENABL_MENU_ACTION_ALTERNATE_SLOT:
    return "ALTERNATE_SLOT";
  case OPENABL_MENU_ACTION_FASTBOOT_START:
    return "FASTBOOT_START";
  case OPENABL_MENU_ACTION_FASTBOOT_STOP:
    return "FASTBOOT_STOP";
  case OPENABL_MENU_ACTION_FASTBOOT_MENU:
    return "FASTBOOT_MENU";
  case OPENABL_MENU_ACTION_BOOT_PREP:
    return "BOOT_PREP";
  case OPENABL_MENU_ACTION_BOOT_ANDROID:
    return "BOOT_ANDROID";
  case OPENABL_MENU_ACTION_BOOT_ANDROID_RECOVERY:
    return "BOOT_ANDROID_RECOVERY";
  case OPENABL_MENU_ACTION_GADGET_PAUSE:
    return "GADGET_PAUSE";
  case OPENABL_MENU_ACTION_GADGET_RESUME:
    return "GADGET_RESUME";
  case OPENABL_MENU_ACTION_CHARGER_BOOT:
    return "CHARGER_BOOT";
  case OPENABL_MENU_ACTION_CHARGER_SCREEN_ON:
    return "CHARGER_SCREEN_ON";
  case OPENABL_MENU_ACTION_CHARGER_SCREEN_OFF:
    return "CHARGER_SCREEN_OFF";
  case OPENABL_MENU_ACTION_NATIVE_KEYMASTER:
    return "NATIVE_KEYMASTER";
  case OPENABL_MENU_ACTION_FLASH_STATUS:
    return "FLASH_STATUS";
  case OPENABL_MENU_ACTION_REFRESH_FLASHED:
    return "REFRESH_FLASHED";
  case OPENABL_MENU_ACTION_BATTERY_OK:
    return "BATTERY_OK";
  }
  return "?";
}

BOOLEAN
MenuHostLocate (OUT MENU_HOST *Out)
{
  EFI_HANDLE *Handles;
  UINTN       Count = LocateHandles (&gOpenAblMenuHostProtocolGuid, &Handles);
  // The host keeps the protocol installed until the menu returns.
  OPENABL_MENU_HOST_PROTOCOL *Protocol =
    Count ? GetProtocol (Handles[0], &gOpenAblMenuHostProtocolGuid) : NULL;

  if (Handles) {
    gBS->FreePool (Handles);
  }
  if (!Protocol) {
    return FALSE;
  }
  Out->Protocol = Protocol;
  return TRUE;
}

// Reads the settings, with the ABL's charger screen flag. A USB boot
// source falls back to Auto when the ABL has no USB host. Then decides
// whether Android boots, and whether the alternative Volume Up boot applies
// (it is on and Volume Up or Home was held).
STATIC VOID
OwnSettings (
  IN OUT MENU_HOST_STATE *State,
  IN BOOLEAN              OffmodeCharging
)
{
  SETTINGS           *Settings = &State->Settings;
  BOOT_DECISION_START Start;

  SettingsLoad (Settings);
  Settings->OffmodeCharging = OffmodeCharging;
  if (Settings->BootSource == BOOT_SOURCE_USB &&
      !(State->Flags & OPENABL_MENU_STATE_USB_HOST)) {
    Settings->BootSource = BOOT_SOURCE_AUTO;
  }
  Start               = MenuHostStateStart (State);
  State->StartAndroid = BootDecisionAndroid (
    &Start, Settings->BootMode == BOOT_MODE_ANDROID, gMenuHostChargerBoot
  );
  State->AltVolumeBoot = BootDecisionAltBoot (&Start, Settings->AltVolumeUp);
}

EFI_STATUS
MenuHostState (
  IN CONST MENU_HOST  *Host,
  OUT MENU_HOST_STATE *Out
)
{
  OPENABL_MENU_STATE Abl    = {0};
  EFI_STATUS         Status = Host->Protocol->GetState (Host->Protocol, &Abl);

  *Out = (MENU_HOST_STATE){0};
  if (Status != EFI_SUCCESS) {
    return Status;
  }
  Out->Flags = Abl.Flags;
  Out->Entry = Abl.Entry;
  Out->Key   = Abl.Key;
  CopyMem (Out->Version, Abl.Version, sizeof (Out->Version));
  OwnSettings (Out, Abl.OffmodeCharging != 0);
  return EFI_SUCCESS;
}

BOOLEAN
MenuHostActionResets (IN UINT32 Action)
{
  switch (Action) {
  case OPENABL_MENU_ACTION_START:
  case OPENABL_MENU_ACTION_RESTART_BOOTLOADER:
  case OPENABL_MENU_ACTION_RECOVERY:
  case OPENABL_MENU_ACTION_EMERGENCY:
  case OPENABL_MENU_ACTION_POWER_OFF:
  case OPENABL_MENU_ACTION_ALTERNATE_SLOT:
    return TRUE;
  }
  return FALSE;
}

EFI_STATUS
MenuHostAction (
  IN CONST MENU_HOST *Host,
  IN UINT32           Action
)
{
  // Undo any USB host bring-up before the device resets.
  if (MenuHostActionResets (Action)) {
    UsbHostBeforeReset ();
  }
  return Host->Protocol->DoAction (Host->Protocol, Action);
}

EFI_STATUS
MenuHostPoll (IN CONST MENU_HOST *Host)
{
  return Host->Protocol->Poll (Host->Protocol);
}

STATIC EFI_STATUS EFIAPI
MenuHostBatteryReject (
  IN  OPENABL_MENU_BATTERY_STATUS *Raw,
  IN  UINT32                        Detail,
  IN  EFI_STATUS                    Result
)
{
  EFI_STATUS TraceResult = Raw->Trace (
    Raw->Context,
    OPENABL_MENU_BATTERY_STAGE_HOST_QUERY_REJECTED,
    0,
    Result,
    Detail
  );
  return EFI_ERROR (TraceResult) ? TraceResult : Result;
}

EFI_STATUS
MenuHostBattery (
  IN CONST MENU_HOST *Host,
  OUT BATTERY_VIEW   *View
)
{
  OPENABL_MENU_BATTERY_STATUS Raw = {0};
  EFI_STATUS                  Status;

  Raw.Trace = MenuHostBatteryTrace;
  Raw.Context = NULL;
  Raw.NativeTrace = MenuHostBatteryNativeTrace;
  Raw.NativeTraceContext = NULL;
  if (View == NULL) {
    return MenuHostBatteryReject (
      &Raw, OPENABL_MENU_BATTERY_DETAIL_REJECT_VIEW_NULL,
      EFI_INVALID_PARAMETER
    );
  }
  *View = (BATTERY_VIEW){0};
  if (Host == NULL) {
    return MenuHostBatteryReject (
      &Raw, OPENABL_MENU_BATTERY_DETAIL_REJECT_HOST_NULL, EFI_UNSUPPORTED
    );
  }
  if (Host->Protocol == NULL) {
    return MenuHostBatteryReject (
      &Raw, OPENABL_MENU_BATTERY_DETAIL_REJECT_PROTOCOL_NULL, EFI_UNSUPPORTED
    );
  }
  if ((Host->Protocol->Flags & OPENABL_MENU_FLAG_BATTERY_STATUS) == 0) {
    return MenuHostBatteryReject (
      &Raw, OPENABL_MENU_BATTERY_DETAIL_REJECT_NO_FLAG, EFI_UNSUPPORTED
    );
  }
  if (Host->Protocol->GetBattery == NULL) {
    return MenuHostBatteryReject (
      &Raw, OPENABL_MENU_BATTERY_DETAIL_REJECT_METHOD_NULL, EFI_UNSUPPORTED
    );
  }
  Status = Host->Protocol->GetBattery (Host->Protocol, &Raw);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  if (Raw.StateOfCharge > 100) {
    *View = (BATTERY_VIEW){0};
    return EFI_PROTOCOL_ERROR;
  }
  *View = (BATTERY_VIEW){
    .Known    = TRUE,
    .Charging = (Raw.PowerState & OPENABL_MENU_BATTERY_CHARGING) != 0,
    .Percent  = Raw.StateOfCharge,
  };
  return EFI_SUCCESS;
}

VOID
MenuHostLog (
  IN CONST MENU_HOST *Host,
  IN CONST CHAR8     *Line
)
{
  Host->Protocol->Log (Host->Protocol, (CONST CHAR8 *)Line);
  AblConsoleProgramLine (Line);
}

VOID EFIAPI
MenuHostLogFn (IN CONST CHAR8 *Line OPTIONAL)
{
  MENU_HOST Host;
  UINTN     Length = 0;
  CHAR8    *Lossy;

  if (!Line) {
    return;
  }
  if (!MenuHostLocate (&Host)) {
    return;
  }
  while (Line[Length]) {
    Length++;
  }
  // Copy only when the line isn't valid UTF-8.
  if (Utf8Valid ((CONST UINT8 *)Line, Length)) {
    MenuHostLog (&Host, (CONST CHAR8 *)Line);
    return;
  }
  Lossy = Utf8Lossy ((CONST UINT8 *)Line, Length);
  if (!Lossy) {
    return;
  }
  MenuHostLog (&Host, Lossy);
  FreePool (Lossy);
}

CHAR8 *
MenuHostText (
  IN CONST CHAR8 *Field,
  IN UINTN        Size
)
{
  UINTN Length = 0;

  while (Length < Size && Field[Length]) {
    Length++;
  }
  return Utf8Lossy ((CONST UINT8 *)Field, Length);
}

BOOT_DECISION_START
MenuHostStateStart (IN CONST MENU_HOST_STATE *State)
{
  return (BOOT_DECISION_START){
    .Key      = State->Key,
    .Fastboot = (State->Entry & OPENABL_MENU_ENTRY_FASTBOOT) != 0,
    .Recovery = (State->Entry & OPENABL_MENU_ENTRY_RECOVERY) != 0,
  };
}
