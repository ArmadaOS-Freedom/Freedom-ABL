/* SPDX-License-Identifier: GPL-3.0-or-later WITH GPL-3.0-linking-source-exception */
/* Copyright (C) 2026-present Open Handheld Collective
 *   https://github.com/OpenHandheldCollective
 */

/* Bounded, read-only PMIC battery queries through the public EFI GLINK
 * protocol. This header is included after OPENABL_BATTERY_V7 is defined. */

#ifndef __OPENABL_BATTERY_GLINK_H__
#define __OPENABL_BATTERY_GLINK_H__

#define OPENABL_GLINK_OWNER_CHARGER 32778u
#define OPENABL_GLINK_MSG_REQUEST_RESPONSE 1u
#define OPENABL_GLINK_OPCODE_BATTERY_INFO 0x0009u
#define OPENABL_GLINK_OPCODE_POWER_SUPPLY_GET 0x0030u
#define OPENABL_GLINK_POWER_SUPPLY_CAPACITY 4u
#define OPENABL_GLINK_CONNECT_POLLS 200u
#define OPENABL_GLINK_RESPONSE_POLLS 200u
#define OPENABL_GLINK_TX_ATTEMPTS 3u
#define OPENABL_GLINK_RX_INTENTS 6u
#define OPENABL_GLINK_PACKET_SIZE 0x1000u
#define OPENABL_GLINK_STALL_US 10000u
#define OPENABL_GLINK_RESPONSE_WORDS 16u
#define OPENABL_GLINK_TPL_CALLBACK 8u

#define OPENABL_DIRECT_FAILURE_DISCONNECT 1u
#define OPENABL_DIRECT_FAILURE_OPEN 2u
#define OPENABL_DIRECT_FAILURE_CONNECT 3u
#define OPENABL_DIRECT_FAILURE_INTENT 4u
#define OPENABL_DIRECT_FAILURE_CLOSE 5u
#define OPENABL_DIRECT_FAILURE_RECONNECT 6u

typedef INT32 OPENABL_GLINK_ERROR;
typedef VOID *OPENABL_GLINK_HANDLE;

typedef struct _OPENABL_GLINK_CLIENT OPENABL_GLINK_CLIENT;

typedef VOID (*OPENABL_GLINK_RX_CALLBACK) (
  IN OPENABL_GLINK_HANDLE Handle,
  IN CONST VOID *Private,
  IN CONST VOID *PacketPrivate,
  IN CONST VOID *Packet,
  IN UINTN Size,
  IN UINTN IntentUsed
);

typedef VOID (*OPENABL_GLINK_TX_CALLBACK) (
  IN OPENABL_GLINK_HANDLE Handle,
  IN CONST VOID *Private,
  IN CONST VOID *PacketPrivate,
  IN CONST VOID *Packet,
  IN UINTN Size
);

typedef VOID (*OPENABL_GLINK_STATE_CALLBACK) (
  IN OPENABL_GLINK_HANDLE Handle,
  IN CONST VOID *Private,
  IN UINT32 Event
);

typedef struct {
  CONST CHAR8 *Transport;
  CONST CHAR8 *RemoteSubsystem;
  CONST CHAR8 *Name;
  UINT32 Options;
  CONST VOID *Private;
  OPENABL_GLINK_RX_CALLBACK NotifyRx;
  VOID *NotifyRxTracerPacket;
  VOID *NotifyRxVector;
  OPENABL_GLINK_TX_CALLBACK NotifyTxDone;
  OPENABL_GLINK_STATE_CALLBACK NotifyState;
  VOID *NotifyRxIntentRequest;
  VOID *NotifyRxIntent;
  VOID *NotifyRxSignals;
  VOID *NotifyRxAbort;
  VOID *NotifyTxAbort;
  UINT32 RemoteIntentTimeout;
  VOID *NotifyAllocate;
  VOID *NotifyDeallocate;
} OPENABL_GLINK_CONFIG;

typedef EFI_STATUS (EFIAPI *OPENABL_GLINK_OPEN) (
  IN OPENABL_GLINK_CONFIG *Config,
  OUT OPENABL_GLINK_HANDLE *Handle,
  OUT OPENABL_GLINK_ERROR *Error
);
typedef EFI_STATUS (EFIAPI *OPENABL_GLINK_CLOSE) (
  IN OPENABL_GLINK_HANDLE Handle,
  OUT OPENABL_GLINK_ERROR *Error
);
typedef EFI_STATUS (EFIAPI *OPENABL_GLINK_TX) (
  IN OPENABL_GLINK_HANDLE Handle,
  IN CONST VOID *PacketPrivate,
  IN CONST VOID *Data,
  IN UINTN Size,
  IN UINT32 Options,
  OUT OPENABL_GLINK_ERROR *Error
);
typedef EFI_STATUS (EFIAPI *OPENABL_GLINK_QUEUE_RX_INTENT) (
  IN OPENABL_GLINK_HANDLE Handle,
  IN CONST VOID *PacketPrivate,
  IN UINTN Size,
  OUT OPENABL_GLINK_ERROR *Error
);
typedef EFI_STATUS (EFIAPI *OPENABL_GLINK_RX_DONE) (
  IN OPENABL_GLINK_HANDLE Handle,
  IN CONST VOID *Packet,
  IN BOOLEAN Reuse,
  OUT OPENABL_GLINK_ERROR *Error
);
typedef EFI_STATUS (EFIAPI *OPENABL_GLINK_RX_POLL) (
  IN OPENABL_GLINK_HANDLE Handle,
  OUT OPENABL_GLINK_ERROR *Error
);

typedef struct {
  UINT64 Revision;
  VOID *RegisterLinkState;
  VOID *DeregisterLinkState;
  OPENABL_GLINK_OPEN GlinkOpen;
  OPENABL_GLINK_CLOSE GlinkClose;
  OPENABL_GLINK_TX GlinkTx;
  VOID *GlinkTxVector;
  OPENABL_GLINK_QUEUE_RX_INTENT GlinkQueueRxIntent;
  OPENABL_GLINK_RX_DONE GlinkRxDone;
  VOID *GlinkSignalsSet;
  VOID *GlinkSignalsLocalGet;
  VOID *GlinkSignalsRemoteGet;
  VOID *GlinkRpmRxPoll;
  VOID *GlinkRpmMaskRxInterrupt;
  VOID *GlinkRpmTeardown;
  VOID *GlinkLinkStatePoll;
  OPENABL_GLINK_RX_POLL GlinkRxPoll;
  VOID *GlinkSsr;
} OPENABL_GLINK_PROTOCOL;

_Static_assert (sizeof (OPENABL_GLINK_CONFIG) == 144,
                "GLINK open-config ABI size");
_Static_assert (offsetof (OPENABL_GLINK_CONFIG, NotifyRx) == 40,
                "GLINK RX callback offset");
_Static_assert (offsetof (OPENABL_GLINK_CONFIG, NotifyState) == 72,
                "GLINK state callback offset");
_Static_assert (offsetof (OPENABL_GLINK_CONFIG, RemoteIntentTimeout) == 120,
                "GLINK intent-timeout offset");
_Static_assert (offsetof (OPENABL_GLINK_PROTOCOL, GlinkOpen) == 24,
                "GLINK open offset");
_Static_assert (offsetof (OPENABL_GLINK_PROTOCOL, GlinkTx) == 40,
                "GLINK TX offset");
_Static_assert (offsetof (OPENABL_GLINK_PROTOCOL, GlinkQueueRxIntent) == 56,
                "GLINK intent offset");
_Static_assert (offsetof (OPENABL_GLINK_PROTOCOL, GlinkRxDone) == 64,
                "GLINK RX-done offset");
_Static_assert (offsetof (OPENABL_GLINK_PROTOCOL, GlinkRxPoll) == 128,
                "GLINK RX-poll offset");

typedef struct {
  EFI_STATUS InfoResult;
  EFI_STATUS CapacityResult;
  EFI_STATUS CloseResult;
  EFI_STATUS ReconnectResult;
  UINT32 InfoSize;
  UINT32 InfoPowerUnit;
  UINT32 InfoDesignCapacity;
  UINT32 InfoLastFullCapacity;
  UINT32 CapacitySize;
  UINT32 CapacityProperty;
  UINT32 CapacityValue;
  UINT32 CapacityReturn;
  UINT32 FailureStage;
  INT32 GlinkError;
} OPENABL_BATTERY_DIRECT_RESULT;

struct _OPENABL_GLINK_CLIENT {
  OPENABL_GLINK_PROTOCOL *Glink;
  OPENABL_GLINK_HANDLE Handle;
  OPENABL_MENU_BATTERY_DIRECT *Services;
  UINT32 ExpectedOpcode;
  UINT32 Response[OPENABL_GLINK_RESPONSE_WORDS];
  UINT32 ResponseSize;
  BOOLEAN Connected;
  BOOLEAN Closed;
  BOOLEAN TxDone;
  BOOLEAN RxNotified;
  EFI_STATUS CallbackError;
  INT32 GlinkError;
};

STATIC inline EFI_STATUS
OpenAblGlinkStatus (
  IN OUT OPENABL_GLINK_CLIENT *Client,
  IN EFI_STATUS Status,
  IN OPENABL_GLINK_ERROR Error
)
{
  Client->GlinkError = Error;
  if (EFI_ERROR (Status)) {
    return Status;
  }
  return Error == 0 ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}

STATIC VOID
OpenAblGlinkState (
  IN OPENABL_GLINK_HANDLE Handle,
  IN CONST VOID *Private,
  IN UINT32 Event
)
{
  OPENABL_GLINK_CLIENT *Client = (OPENABL_GLINK_CLIENT *)Private;
  (VOID)Handle;
  if (Client == NULL) {
    return;
  }
  if (Event == 0) {
    Client->Connected = TRUE;
    Client->Closed = FALSE;
  } else {
    Client->Connected = FALSE;
    Client->Closed = TRUE;
  }
}

STATIC VOID
OpenAblGlinkTxDone (
  IN OPENABL_GLINK_HANDLE Handle,
  IN CONST VOID *Private,
  IN CONST VOID *PacketPrivate,
  IN CONST VOID *Packet,
  IN UINTN Size
)
{
  OPENABL_GLINK_CLIENT *Client = (OPENABL_GLINK_CLIENT *)Private;
  (VOID)Handle;
  (VOID)PacketPrivate;
  (VOID)Packet;
  (VOID)Size;
  if (Client != NULL) {
    Client->TxDone = TRUE;
  }
}

STATIC VOID
OpenAblGlinkRx (
  IN OPENABL_GLINK_HANDLE Handle,
  IN CONST VOID *Private,
  IN CONST VOID *PacketPrivate,
  IN CONST VOID *Packet,
  IN UINTN Size,
  IN UINTN IntentUsed
)
{
  OPENABL_GLINK_CLIENT *Client = (OPENABL_GLINK_CLIENT *)Private;
  CONST UINT32 *Words = (CONST UINT32 *)Packet;
  OPENABL_GLINK_ERROR Error = 0;
  EFI_STATUS Status;
  UINTN CopySize;
  UINTN Index;

  (VOID)IntentUsed;
  if ((Client == NULL) || (Client->Glink == NULL)) {
    return;
  }
  if ((PacketPrivate == Client) && (Packet != NULL) &&
      (Size >= 12) && (Words[0] == OPENABL_GLINK_OWNER_CHARGER) &&
      (Words[1] == OPENABL_GLINK_MSG_REQUEST_RESPONSE) &&
      (Words[2] == Client->ExpectedOpcode) && !Client->RxNotified) {
    CopySize = Size < sizeof (Client->Response)
                 ? Size : sizeof (Client->Response);
    for (Index = 0; Index < CopySize; Index++) {
      ((UINT8 *)Client->Response)[Index] = ((CONST UINT8 *)Packet)[Index];
    }
    Client->ResponseSize = Size > MAX_UINT32 ? MAX_UINT32 : (UINT32)Size;
    Client->RxNotified = TRUE;
  }
  Status = Client->Glink->GlinkRxDone (Handle, Packet, TRUE, &Error);
  Status = OpenAblGlinkStatus (Client, Status, Error);
  if (EFI_ERROR (Status) && !EFI_ERROR (Client->CallbackError)) {
    Client->CallbackError = Status;
  }
}

STATIC inline VOID
OpenAblGlinkStall (
  IN OPENABL_GLINK_CLIENT *Client
)
{
  if (Client->Services->Stall != NULL) {
    Client->Services->Stall (OPENABL_GLINK_STALL_US);
  }
}

STATIC inline EFI_STATUS
OpenAblGlinkPoll (
  IN OUT OPENABL_GLINK_CLIENT *Client
)
{
  OPENABL_GLINK_ERROR Error = 0;
  EFI_STATUS Status = Client->Glink->GlinkRxPoll (Client->Handle, &Error);
  return OpenAblGlinkStatus (Client, Status, Error);
}

STATIC inline EFI_STATUS
OpenAblGlinkQuery (
  IN OUT OPENABL_GLINK_CLIENT *Client,
  IN UINT32 Opcode,
  IN UINT32 Property
)
{
  UINT32 Request[6] = {
    OPENABL_GLINK_OWNER_CHARGER,
    OPENABL_GLINK_MSG_REQUEST_RESPONSE,
    Opcode,
    0,
    Property,
    0
  };
  UINTN RequestSize = Opcode == OPENABL_GLINK_OPCODE_BATTERY_INFO ? 16u : 24u;
  EFI_STATUS Status = EFI_DEVICE_ERROR;
  EFI_STATUS PollStatus = EFI_SUCCESS;
  OPENABL_GLINK_ERROR Error = 0;
  UINTN Attempt;

  Client->ExpectedOpcode = Opcode;
  Client->ResponseSize = 0;
  Client->TxDone = FALSE;
  Client->RxNotified = FALSE;
  Client->CallbackError = EFI_SUCCESS;
  for (Attempt = 0; Attempt < OPENABL_GLINK_TX_ATTEMPTS; Attempt++) {
    Error = 0;
    Status = Client->Glink->GlinkTx (
      Client->Handle, Client, Request, RequestSize, 0, &Error
    );
    Status = OpenAblGlinkStatus (Client, Status, Error);
    if (!EFI_ERROR (Status)) {
      break;
    }
    OpenAblGlinkStall (Client);
    (VOID)OpenAblGlinkPoll (Client);
  }
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (Attempt = 0; Attempt < OPENABL_GLINK_RESPONSE_POLLS; Attempt++) {
    OpenAblGlinkStall (Client);
    PollStatus = OpenAblGlinkPoll (Client);
    if (Client->RxNotified) {
      break;
    }
    if (!Client->Connected) {
      return EFI_DEVICE_ERROR;
    }
  }
  if (!Client->RxNotified) {
    return EFI_ERROR (PollStatus) ? PollStatus : EFI_TIMEOUT;
  }
  if (EFI_ERROR (Client->CallbackError)) {
    return Client->CallbackError;
  }
  if ((Client->ResponseSize < 24) ||
      (Client->Response[0] != OPENABL_GLINK_OWNER_CHARGER) ||
      (Client->Response[1] != OPENABL_GLINK_MSG_REQUEST_RESPONSE) ||
      (Client->Response[2] != Opcode)) {
    return EFI_PROTOCOL_ERROR;
  }
  return EFI_SUCCESS;
}

STATIC inline EFI_STATUS EFIAPI
OpenAblBatteryDirectProbe (
  IN VOID *Protocol,
  IN OPENABL_MENU_BATTERY_DIRECT *Services,
  OUT OPENABL_BATTERY_DIRECT_RESULT *Out
)
{
  OPENABL_BATTERY_V7 *V7 = (OPENABL_BATTERY_V7 *)Protocol;
  OPENABL_GLINK_PROTOCOL *Glink;
  OPENABL_GLINK_CLIENT Client;
  OPENABL_GLINK_CONFIG Config;
  OPENABL_GLINK_ERROR Error = 0;
  EFI_STATUS Status;
  EFI_STATUS Overall = EFI_SUCCESS;
  UINTN OldTpl = 0;
  UINTN Index;
  BOOLEAN Opened = FALSE;
  BOOLEAN Raised = FALSE;
  BOOLEAN Disconnected = FALSE;

  if ((Protocol == NULL) || (Services == NULL) || (Out == NULL) ||
      (Services->Glink == NULL)) {
    return EFI_INVALID_PARAMETER;
  }
  *Out = (OPENABL_BATTERY_DIRECT_RESULT){
    .InfoResult = EFI_NOT_READY,
    .CapacityResult = EFI_NOT_READY,
    .CloseResult = EFI_SUCCESS,
    .ReconnectResult = EFI_SUCCESS
  };
  if ((V7->Revision != OPENABL_BATTERY_REVISION_V1000C) ||
      (V7->Disconnect == NULL) || (V7->Connect == NULL)) {
    Out->InfoResult = EFI_UNSUPPORTED;
    Out->CapacityResult = EFI_UNSUPPORTED;
    return EFI_UNSUPPORTED;
  }
  Glink = (OPENABL_GLINK_PROTOCOL *)Services->Glink;
  if ((Glink->GlinkOpen == NULL) || (Glink->GlinkClose == NULL) ||
      (Glink->GlinkTx == NULL) || (Glink->GlinkQueueRxIntent == NULL) ||
      (Glink->GlinkRxDone == NULL) || (Glink->GlinkRxPoll == NULL)) {
    Out->InfoResult = EFI_UNSUPPORTED;
    Out->CapacityResult = EFI_UNSUPPORTED;
    return EFI_UNSUPPORTED;
  }

  Status = V7->Disconnect ();
  if (EFI_ERROR (Status)) {
    Out->FailureStage = OPENABL_DIRECT_FAILURE_DISCONNECT;
    Out->InfoResult = Status;
    Out->CapacityResult = Status;
    return Status;
  }
  Disconnected = TRUE;
  if (Services->RaiseTPL != NULL) {
    OldTpl = Services->RaiseTPL (OPENABL_GLINK_TPL_CALLBACK);
    Raised = TRUE;
  }

  Client = (OPENABL_GLINK_CLIENT){
    .Glink = Glink,
    .Services = Services,
    .Closed = TRUE,
    .CallbackError = EFI_SUCCESS
  };
  Config = (OPENABL_GLINK_CONFIG){
    .Transport = "SMEM",
    .RemoteSubsystem = "soccp",
    .Name = "PMIC_RTR_SOCCP_APPS",
    .Private = &Client,
    .NotifyRx = OpenAblGlinkRx,
    .NotifyTxDone = OpenAblGlinkTxDone,
    .NotifyState = OpenAblGlinkState
  };
  Error = 0;
  Status = Glink->GlinkOpen (&Config, &Client.Handle, &Error);
  Status = OpenAblGlinkStatus (&Client, Status, Error);
  if (EFI_ERROR (Status)) {
    Overall = Status;
    Out->FailureStage = OPENABL_DIRECT_FAILURE_OPEN;
    goto Restore;
  }
  Opened = TRUE;

  for (Index = 0; Index < OPENABL_GLINK_CONNECT_POLLS; Index++) {
    (VOID)OpenAblGlinkPoll (&Client);
    if (Client.Connected) {
      break;
    }
    OpenAblGlinkStall (&Client);
  }
  if (!Client.Connected) {
    Overall = EFI_TIMEOUT;
    Out->FailureStage = OPENABL_DIRECT_FAILURE_CONNECT;
    goto CloseChannel;
  }

  for (Index = 0; Index < OPENABL_GLINK_RX_INTENTS; Index++) {
    Error = 0;
    Status = Glink->GlinkQueueRxIntent (
      Client.Handle, &Client, OPENABL_GLINK_PACKET_SIZE, &Error
    );
    Status = OpenAblGlinkStatus (&Client, Status, Error);
    if (EFI_ERROR (Status)) {
      Overall = Status;
      Out->FailureStage = OPENABL_DIRECT_FAILURE_INTENT;
      goto CloseChannel;
    }
  }

  Out->InfoResult = OpenAblGlinkQuery (
    &Client, OPENABL_GLINK_OPCODE_BATTERY_INFO, 0
  );
  Out->InfoSize = Client.ResponseSize;
  if (!EFI_ERROR (Out->InfoResult)) {
    Out->InfoPowerUnit = Client.Response[3];
    Out->InfoDesignCapacity = Client.Response[4];
    Out->InfoLastFullCapacity = Client.Response[5];
  }

  Out->CapacityResult = OpenAblGlinkQuery (
    &Client, OPENABL_GLINK_OPCODE_POWER_SUPPLY_GET,
    OPENABL_GLINK_POWER_SUPPLY_CAPACITY
  );
  Out->CapacitySize = Client.ResponseSize;
  if (Client.ResponseSize >= 24) {
    Out->CapacityProperty = Client.Response[3];
    Out->CapacityValue = Client.Response[4];
    Out->CapacityReturn = Client.Response[5];
  }
  if (!EFI_ERROR (Out->CapacityResult) &&
      ((Out->CapacityProperty != OPENABL_GLINK_POWER_SUPPLY_CAPACITY) ||
       (Out->CapacityReturn != 0))) {
    Out->CapacityResult = EFI_PROTOCOL_ERROR;
  }

CloseChannel:
  Error = 0;
  Status = Glink->GlinkClose (Client.Handle, &Error);
  Status = OpenAblGlinkStatus (&Client, Status, Error);
  if (!EFI_ERROR (Status)) {
    for (Index = 0; Index < OPENABL_GLINK_CONNECT_POLLS; Index++) {
      (VOID)OpenAblGlinkPoll (&Client);
      if (Client.Closed) {
        break;
      }
      OpenAblGlinkStall (&Client);
    }
    if (!Client.Closed) {
      Status = EFI_TIMEOUT;
    }
  }
  Out->CloseResult = Status;
  if (EFI_ERROR (Status) && !EFI_ERROR (Overall)) {
    Overall = Status;
    Out->FailureStage = OPENABL_DIRECT_FAILURE_CLOSE;
  }

Restore:
  if (Raised && (Services->RestoreTPL != NULL)) {
    Services->RestoreTPL (OldTpl);
  }
  if (Disconnected) {
    Out->ReconnectResult = V7->Connect (Protocol);
    if (EFI_ERROR (Out->ReconnectResult) && !EFI_ERROR (Overall)) {
      Overall = Out->ReconnectResult;
      Out->FailureStage = OPENABL_DIRECT_FAILURE_RECONNECT;
    }
  }
  if (Opened) {
    Out->GlinkError = Client.GlinkError;
  }
  if (Out->InfoResult == EFI_NOT_READY) {
    Out->InfoResult = Overall;
  }
  if (Out->CapacityResult == EFI_NOT_READY) {
    Out->CapacityResult = Overall;
  }
  return Overall;
}

#endif /* __OPENABL_BATTERY_GLINK_H__ */
