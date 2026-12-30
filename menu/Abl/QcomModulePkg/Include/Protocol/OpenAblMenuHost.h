/* SPDX-License-Identifier: GPL-3.0-or-later WITH GPL-3.0-linking-source-exception */
/* Copyright (C) 2026-present Open Handheld Collective
 *   https://github.com/OpenHandheldCollective
 */

/*
 * OpenAblMenuHost - protocols shared with the OpenABL program
 */

#ifndef __OPENABL_MENU_HOST_H__
#define __OPENABL_MENU_HOST_H__

#define OPENABL_MENU_HOST_PROTOCOL_GUID                                        \
  {                                                                            \
    0x6b3c9a52, 0x1f4e, 0x4d2a,                                                \
    {                                                                          \
      0x9c, 0x61, 0x2e, 0x7f, 0x0a, 0x5d, 0x83, 0xb4                           \
    }                                                                          \
  }

#define OPENABL_MENU_FLAG_EARLY BIT0
#define OPENABL_MENU_FLAG_MAIN  BIT1
#define OPENABL_MENU_FLAG_BATTERY_STATUS BIT2

#define OPENABL_MENU_BATTERY_ON_LINE BIT0
#define OPENABL_MENU_BATTERY_DISCHARGING BIT1
#define OPENABL_MENU_BATTERY_CHARGING BIT2
#define OPENABL_MENU_BATTERY_CRITICAL BIT3

/* Persistent battery diagnostic stages. */
#define OPENABL_MENU_BATTERY_STAGE_HOST_LOCATE_BEFORE 1u
#define OPENABL_MENU_BATTERY_STAGE_HOST_LOCATE_AFTER 2u
#define OPENABL_MENU_BATTERY_STAGE_HOST_PROTOCOL_MISSING 3u
#define OPENABL_MENU_BATTERY_STAGE_REVISION_READ 4u
#define OPENABL_MENU_BATTERY_STAGE_REVISION_UNKNOWN 5u
#define OPENABL_MENU_BATTERY_STAGE_METHOD_NULL 6u
#define OPENABL_MENU_BATTERY_STAGE_CONNECT_BEFORE 7u
#define OPENABL_MENU_BATTERY_STAGE_CONNECT_AFTER 8u
#define OPENABL_MENU_BATTERY_STAGE_LINK_BEFORE 9u
#define OPENABL_MENU_BATTERY_STAGE_LINK_AFTER 10u
#define OPENABL_MENU_BATTERY_STAGE_CHANNEL_CLOSED 11u
#define OPENABL_MENU_BATTERY_STAGE_STATUS_BEFORE 12u
#define OPENABL_MENU_BATTERY_STAGE_STATUS_AFTER 13u
#define OPENABL_MENU_BATTERY_STAGE_SOC_RANGE 14u
#define OPENABL_MENU_BATTERY_STAGE_HOST_QUERY_REJECTED 15u
/* RAW diagnostic stages: Result carries packed raw fields, not EFI_STATUS.
 * Stage 16: Detail=SOC; Result=(UINT32)ChargeCurrent |
 *          ((UINT64)(UINT32)BatteryVoltage << 32).
 * Stage 17: Detail=SOC CentiPct; Result=(UINT32)BatteryTemperature.
 * Stage 18: Detail=ChargingSource; Result=PowerState. */
#define OPENABL_MENU_BATTERY_STAGE_NATIVE_CURRENT_VOLTAGE 16u
#define OPENABL_MENU_BATTERY_STAGE_NATIVE_TEMP_CENTI 17u
#define OPENABL_MENU_BATTERY_STAGE_NATIVE_CHARGING_SOURCE 18u
/* Version 2 full-native snapshots, used only after an invalid first SOC. */
#define OPENABL_MENU_BATTERY_STAGE_NATIVE_SNAPSHOT_FIRST 19u
#define OPENABL_MENU_BATTERY_STAGE_NATIVE_SNAPSHOT_SECOND 20u
/* Bounded GetBatteryCount warm-up; Detail is the number of calls. Logged
 * only after a retry or final failure, not after an immediate success. */
#define OPENABL_MENU_BATTERY_STAGE_COUNT_AFTER 21u
/* Exact-fingerprint diagnostic retry of the stock battery-info request. */
#define OPENABL_MENU_BATTERY_STAGE_INFO_RETRY_AFTER 22u
/* Read-only QBG fuel-gauge dump; Detail is the returned UINT32 word count. */
#define OPENABL_MENU_BATTERY_STAGE_QBG_AFTER 23u

/* Detail reason codes for HOST_QUERY_REJECTED. */
#define OPENABL_MENU_BATTERY_DETAIL_REJECT_VIEW_NULL 1u
#define OPENABL_MENU_BATTERY_DETAIL_REJECT_HOST_NULL 2u
#define OPENABL_MENU_BATTERY_DETAIL_REJECT_PROTOCOL_NULL 3u
#define OPENABL_MENU_BATTERY_DETAIL_REJECT_NO_FLAG 4u
#define OPENABL_MENU_BATTERY_DETAIL_REJECT_METHOD_NULL 5u
#define OPENABL_MENU_BATTERY_DETAIL_REJECT_LOCATE 6u
#define OPENABL_MENU_BATTERY_DETAIL_REJECT_PROTOCOL_MISSING 7u

/* State Flags. */
#define OPENABL_MENU_STATE_USB_HOST       BIT0
#define OPENABL_MENU_STATE_ALTERNATE_SLOT BIT1
#define OPENABL_MENU_STATE_VM_ENABLED     BIT2

#define OPENABL_MENU_ENTRY_FASTBOOT BIT0
#define OPENABL_MENU_ENTRY_RECOVERY BIT1

#define OPENABL_MENU_ACTION_START                 1
#define OPENABL_MENU_ACTION_RESTART_BOOTLOADER    2
#define OPENABL_MENU_ACTION_RECOVERY              3
#define OPENABL_MENU_ACTION_EMERGENCY             4
#define OPENABL_MENU_ACTION_POWER_OFF             5
#define OPENABL_MENU_ACTION_ALTERNATE_SLOT        6
#define OPENABL_MENU_ACTION_FASTBOOT_START        7
#define OPENABL_MENU_ACTION_FASTBOOT_STOP         8
#define OPENABL_MENU_ACTION_FASTBOOT_MENU         9
#define OPENABL_MENU_ACTION_BOOT_PREP             10
#define OPENABL_MENU_ACTION_BOOT_ANDROID          11
#define OPENABL_MENU_ACTION_BOOT_ANDROID_RECOVERY 12
/* Fastboot's USB gadget off and on, for USB host. */
#define OPENABL_MENU_ACTION_GADGET_PAUSE          13
#define OPENABL_MENU_ACTION_GADGET_RESUME         14
/* EFI_SUCCESS if the device powered on to charge. */
#define OPENABL_MENU_ACTION_CHARGER_BOOT          16
#define OPENABL_MENU_ACTION_CHARGER_SCREEN_ON     17
#define OPENABL_MENU_ACTION_CHARGER_SCREEN_OFF    18
/* Just before a Linux image starts, on an unlocked device: gives Keymaster
 * the unlocked (ORANGE) boot state Android would, so Android's storage keys
 * work. Once per boot, so Android then needs a restart. Failure is not fatal.
 */
#define OPENABL_MENU_ACTION_NATIVE_KEYMASTER      19
/* EFI_NOT_READY during a fastboot download or write, EFI_SUCCESS when idle. */
#define OPENABL_MENU_ACTION_FLASH_STATUS          20
/* Once fastboot is idle, reconnects the filesystems on the partitions it
 * flashed or erased since the last call: EFI_SUCCESS. EFI_NOT_FOUND when
 * nothing was written, EFI_NOT_READY while fastboot is busy. Polled, so not
 * logged. */
#define OPENABL_MENU_ACTION_REFRESH_FLASHED       21
/* EFI_NOT_READY if the battery is too low to flash, EFI_UNSUPPORTED if it
 * can't be checked (no ChargerEx, as on SM6115). */
#define OPENABL_MENU_ACTION_BATTERY_OK            22

typedef struct {
  UINT8  OffmodeCharging; /* Qualcomm's charger screen flag */
  UINT8  Flags;           /* OPENABL_MENU_STATE_* */
  UINT8  Entry;           /* OPENABL_MENU_ENTRY_* */
  UINT8  Reserved;
  UINT16 Key;             /* the key held at the start, a SCAN_* code */
  CHAR8  Version[32];     /* the ABL's version */
} OPENABL_MENU_STATE;

typedef struct _OPENABL_MENU_HOST_PROTOCOL OPENABL_MENU_HOST_PROTOCOL;

typedef EFI_STATUS (EFIAPI *OPENABL_MENU_GET_STATE) (
    IN OPENABL_MENU_HOST_PROTOCOL *This, OUT OPENABL_MENU_STATE *State);

typedef EFI_STATUS (EFIAPI *OPENABL_MENU_DO_ACTION) (
    IN OPENABL_MENU_HOST_PROTOCOL *This, IN UINT32 Action);

/* Serves fastboot. Anything but EFI_SUCCESS tells the program to leave. */
typedef EFI_STATUS (EFIAPI *OPENABL_MENU_POLL) (
    IN OPENABL_MENU_HOST_PROTOCOL *This);

typedef VOID (EFIAPI *OPENABL_MENU_LOG) (
    IN OPENABL_MENU_HOST_PROTOCOL *This, IN CONST CHAR8 *Line);

/* Optional synchronous trace callback. It runs before and after firmware
 * calls; an error stops further firmware calls and is returned. Context is
 * caller-owned and passed through unchanged. */
typedef EFI_STATUS (EFIAPI *OPENABL_MENU_BATTERY_TRACE) (
  IN VOID       *Context,
  IN UINT32     Stage,
  IN UINT64     Revision,
  IN EFI_STATUS Result,
  IN UINT32     Detail
);

/* Full 28-byte native snapshot, preserved as a version 2 diagnostic slot. */
typedef EFI_STATUS (EFIAPI *OPENABL_MENU_BATTERY_NATIVE_TRACE) (
  IN VOID         *Context,
  IN UINT32       Stage,
  IN UINT64       Revision,
  IN EFI_STATUS   Result,
  IN CONST UINT32 *Native
);

typedef struct {
  UINT32 StateOfCharge;
  INT32  ChargeCurrent;
  INT32  BatteryVoltage;
  INT32  BatteryTemperature;
  UINT32 PowerState;
  UINT32 ChargingSource;
  OPENABL_MENU_BATTERY_TRACE Trace;
  VOID                         *Context;
  OPENABL_MENU_BATTERY_NATIVE_TRACE NativeTrace;
  VOID                                *NativeTraceContext;
} OPENABL_MENU_BATTERY_STATUS;

typedef EFI_STATUS (EFIAPI *OPENABL_MENU_GET_BATTERY) (
  IN OPENABL_MENU_HOST_PROTOCOL *This,
  OUT OPENABL_MENU_BATTERY_STATUS *Status
);

struct _OPENABL_MENU_HOST_PROTOCOL {
  UINT32                 Flags; /* OPENABL_MENU_FLAG_* */
  OPENABL_MENU_GET_STATE GetState;
  OPENABL_MENU_DO_ACTION DoAction;
  OPENABL_MENU_POLL      Poll;
  OPENABL_MENU_LOG       Log;
  OPENABL_MENU_GET_BATTERY GetBattery;
};

extern EFI_GUID gOpenAblMenuHostProtocolGuid;

#define OPENABL_STORAGE_PROTOCOL_GUID                                          \
  {                                                                            \
    0x9e1f4c27, 0x3b6d, 0x4a58,                                                \
    {                                                                          \
      0x8c, 0x0e, 0x7d, 0x2a, 0x5f, 0x13, 0xb6, 0xe9                           \
    }                                                                          \
  }

typedef struct _OPENABL_STORAGE_PROTOCOL OPENABL_STORAGE_PROTOCOL;

typedef VOID (EFIAPI *OPENABL_STORAGE_LOG) (IN CONST CHAR8 *Line);

typedef EFI_STATUS (EFIAPI *OPENABL_STORAGE_ANDROID_PARAMS) (
    IN OPENABL_STORAGE_PROTOCOL *This, OUT CHAR8 *Params OPTIONAL,
    IN OUT UINTN *Size, IN OPENABL_STORAGE_LOG Log OPTIONAL);

#define OPENABL_PREP_BOOT BIT0
typedef VOID (EFIAPI *OPENABL_STORAGE_BOOT_PREP) (
    IN OPENABL_STORAGE_PROTOCOL *This, IN UINT32 Flags,
    IN OPENABL_STORAGE_LOG Log OPTIONAL);

typedef EFI_STATUS (EFIAPI *OPENABL_STORAGE_RUN) (
    IN OPENABL_STORAGE_PROTOCOL *This);

typedef VOID (EFIAPI *OPENABL_STORAGE_LOG_SINK) (
    IN CONST UINT8 *Buffer, IN UINTN Size);

/* Copies the newest *Size bytes of the log at most to Buffer, oldest first,
 * and sets *Size to the bytes copied. With no Buffer, sets *Size to the bytes
 * the log holds. The first line may be cut short. */
typedef EFI_STATUS (EFIAPI *OPENABL_STORAGE_LOG_READ) (
    IN OPENABL_STORAGE_PROTOCOL *This, OUT UINT8 *Buffer OPTIONAL,
    IN OUT UINTN *Size);

struct _OPENABL_STORAGE_PROTOCOL {
  OPENABL_STORAGE_ANDROID_PARAMS AndroidParams;
  OPENABL_STORAGE_BOOT_PREP      BootPrep;
  OPENABL_STORAGE_RUN            Run;
  OPENABL_STORAGE_LOG_SINK       LogSink;
  OPENABL_STORAGE_LOG_READ       LogRead;
};

#endif /* __OPENABL_MENU_HOST_H__ */
