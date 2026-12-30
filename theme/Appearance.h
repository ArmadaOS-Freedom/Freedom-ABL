/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "Efi/Efi.h"

// This preference belongs to FABL alone, independent of boot and slot state.
STATIC EFI_GUID mAppearanceGuid = {
  0xc74b16c8, 0x2e4f, 0x4b23, {0xa7, 0x71, 0x96, 0x24, 0xc9, 0xc7, 0x84, 0x27}
};
STATIC CHAR16 mAppearanceName[] = L"FreedomAblDayTheme";

STATIC BOOLEAN
AppearanceLoad (VOID)
{
  UINT8 Day = 0;
  UINTN Size = sizeof (Day);
  return gRT && gRT->GetVariable &&
         gRT->GetVariable (mAppearanceName, &mAppearanceGuid, NULL, &Size, &Day) == EFI_SUCCESS &&
         Size == sizeof (Day) && Day == 1;
}

STATIC BOOLEAN
AppearanceSave (IN BOOLEAN Day)
{
  UINT8 Value = Day ? 1 : 0;
  return gRT && gRT->SetVariable &&
         gRT->SetVariable (mAppearanceName, &mAppearanceGuid,
           EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS,
           sizeof (Value), &Value) == EFI_SUCCESS;
}
