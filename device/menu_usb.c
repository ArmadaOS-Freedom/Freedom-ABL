// SPDX-License-Identifier: GPL-3.0-or-later
// Fastboot wire format only. No download buffer, flash or general OEM dispatcher.
#include "efi/firmware.h"
#include "menu_usb.h"
#include "boot_options.h"
#include "arm64_inputs.h"
#include "boot_catalog.h"
#include "bindings.h"
#include "control_profile.h"
#include <Protocol/EFIUsbDevice.h>
#include <Protocol/EFIRng.h>

#define XFER 4096
#define RX 0x01
#define TX 0x81
static EFI_GUID controller={0x1c0cffce,0xfc8d,0x4e44,{0x8c,0x78,0x9c,0x9e,0x5b,0x53,0x0d,0x36}};
static EFI_GUID function={0xd9d9ce48,0x44b8,0x4f49,{0x8e,0x3e,0x2a,0x3b,0x92,0x7d,0xc6,0xc1}};
static EFI_GUID random_source={0x3152bca5,0xeade,0x433d,{0x86,0x2e,0xc0,0x1c,0xdc,0x29,0x1f,0x44}};
static EFI_GUID raw_alg={0xe43176d7,0xb6e8,0x4827,{0xb7,0x84,0x7f,0xfd,0xc4,0xb6,0x85,0x61}};

// Match the board's existing Fastboot interface and WinUSB binding. A per-key
// serial and separate getvars distinguish FABL from stock and Android fastbootd.
static UINT8 dev[]={18,1,0x10,2,0,0,0,64,0xd1,0x18,0x0d,0xd0,0,1,1,2,3,1};
static UINT8 ssdev[]={18,1,0,3,0,0,0,9,0xd1,0x18,0x0d,0xd0,0,1,1,2,3,1};
static UINT8 cfg[]={9,2,32,0,1,1,0,0x80,16, 9,4,0,0,2,0xff,0x42,3,4,
    7,5,TX,2,0,2,0, 7,5,RX,2,0,2,0};
static UINT8 sscfg[]={9,2,44,0,1,1,0,0x80,16, 9,4,0,0,2,0xff,0x42,3,4,
    7,5,TX,2,0,4,0, 6,48,0,0,0,0, 7,5,RX,2,0,4,0, 6,48,0,0,0,0};
static UINT8 qualifier[]={10,6,0,2,0xff,0xff,0xff,64,1,0};
static UINT8 bos[]={5,15,22,0,2, 7,16,2,6,0,0,0, 10,16,3,0,14,0,1,7,0x65,0};
static VOID *configs[]={cfg},*ssconfigs[]={sscfg};
static UINT8 labels[5][64]={{4,3,9,4}};
static EFI_USB_STRING_DESCRIPTOR *strings[5];
static USB_DEVICE_DESCRIPTOR_SET device;
static EFI_USB_DEVICE_PROTOCOL *usb;
static EFI_QCOM_RNG_PROTOCOL *rng;
static VOID *rx,*tx;
static BOOLEAN started,connected,receiving,transmitting;
static RemoteKey after_send;
static MenuAuth auth;
static char requested_focus[60];
extern const char freedom_profile_id[];
#ifdef FABL_NATIVE_DISK
extern char freedom_native_report[60];
#else
extern char freedom_file_stats[60];
extern char freedom_disk_context[60];
#endif

static void EFIAPI initialized(EFI_EVENT event,VOID *context) {}

static void usb_descriptors(void) {
    const char *names[]={"","Freedom","FreedomABL",paired_serial,"Fastboot"};
    for (UINTN i=0;i<5;i++) {
        strings[i]=(VOID *)labels[i];
        if (!i) continue;
        UINTN n=AsciiStrLen(names[i]);
        labels[i][0]=(UINT8)(2+n*2);
        labels[i][1]=3;
        for (UINTN k=0;k<n;k++) labels[i][2+k*2]=(UINT8)names[i][k];
    }
    device=(USB_DEVICE_DESCRIPTOR_SET){(VOID *)dev,configs,(VOID *)ssdev,ssconfigs,
        (VOID *)qualifier,bos,5,strings};
}

static BOOLEAN fresh(CHAR8 *out) {
    static const char digits[]="0123456789abcdef";
    UINT64 nonce[2]={0,0};
    menu_clear(&auth);
    if (!rng || !rng->GetRNG) return FALSE;
    for (UINTN i=0;i<2;i++)
        if (rng->GetRNG(rng,&raw_alg,8,(UINT8 *)&nonce[i])!=EFI_SUCCESS) return FALSE;
    if (nonce[0]==nonce[1] || !menu_begin(&auth,(UINT8 *)nonce,ClockNowMs())) return FALSE;
    for (UINTN i=0;i<16;i++) {
        out[2*i]=digits[auth.nonce[i]>>4];
        out[2*i+1]=digits[auth.nonce[i]&15];
    }
    out[32]=0;
    return TRUE;
}

static void receive(void) {
    if (!started || !connected || transmitting || receiving || !rx) return;
    ZeroMem(rx,XFER);
    receiving=usb->Send(RX,511,rx)==EFI_SUCCESS;
    if (!receiving) trace("USB_RX_ERROR");
}

static void answer(const char *prefix,const char *msg,RemoteKey pending) {
    UINTN size=AsciiStrLen(msg);
    if (size>59) {prefix="FAIL";msg="response size";size=13;pending=REMOTE_NONE;}
    CopyMem(tx,prefix,4);
    CopyMem((UINT8 *)tx+4,msg,size);
    transmitting=usb->Send(TX,4+size,tx)==EFI_SUCCESS;
    after_send=transmitting?pending:REMOTE_NONE;
    if (!transmitting) {
        trace("USB_TX_ERROR");
        receive();
    }
}

static BOOLEAN same(const char *lhs,const char *rhs) {
    return TextEqStr(TextOf(lhs),rhs);
}

// Report only standard booleans and the existence of public signature lists.
// Never copy a key database, write a variable or change the verification mode.
extern char freedom_boot_fs(void);
extern const char *freedom_execution_report(void);
#if defined(FABL_TB323FU_DEFER_LOG) || defined(FABL_NATIVE_DISK)
extern const char *freedom_deferred_report(void);
#endif
static EFI_GUID global_var={0x8be4df61,0x93ca,0x11d2,{0xaa,0x0d,0,0xe0,0x98,0x03,0x2b,0x8c}};
static EFI_GUID signature_list={0xd719b2cb,0x3d3a,0x4596,{0xa3,0xbc,0xda,0xd0,0x0e,0x67,0x65,0x6f}};

static char read_flag(CHAR16 *name,EFI_GUID *guid,BOOLEAN presence) {
    if (!gST->RuntimeServices || !gST->RuntimeServices->GetVariable) return '?';
    UINT8 data=0;
    UINTN len=presence?0:1;
    EFI_STATUS r=gST->RuntimeServices->GetVariable(name,guid,NULL,&len,&data);
    if (r==EFI_NOT_FOUND) return '-';
    if (presence) return r==EFI_BUFFER_TOO_SMALL && len ? '1' : '?';
    return r==EFI_SUCCESS && len==1 && data<2 ? '0'+data : '?';
}

static const char *platform_summary(void) {
    static char answer[]="v1/????" "/??" "/?";
    if (answer[3]=='?') {
        answer[3]=read_flag(L"SecureBoot",&global_var,FALSE);
        answer[4]=read_flag(L"SetupMode",&global_var,FALSE);
        answer[5]=read_flag(L"AuditMode",&global_var,FALSE);
        answer[6]=read_flag(L"DeployedMode",&global_var,FALSE);
        answer[8]=read_flag(L"db",&signature_list,TRUE);
        answer[9]=read_flag(L"dbx",&signature_list,TRUE);
        answer[11]=freedom_boot_fs();
    }
    return answer;
}

static const char *catalog_reply(void) {
    // One bounded pass per menu invocation, even if USB reconnects.
    static char result[32];
    if (!result[0])
        boot_catalog(gST->RuntimeServices,&global_var,&part_ARMADA_BOOT,
                     catalog_path12,catalog_path13,result);
    return result;
}

#ifdef FABL_NATIVE_DISK
BOOLEAN native_banks(RamPartitionEntry banks[64],UINT32 *n) {
    UINT64 bytes=0;
    UINT32 empty=0;
    return arm64_ram(gBS,banks,n,&bytes,&empty)=='R';
}
#endif

static void request(UINTN n,const char *status,BOOLEAN main_menu) {
    char *s=rx;
    if (!n || n>64) goto bad;
    for (UINTN i=0;i<n;i++) if (s[i]<' ' || s[i]>'~') goto bad;
    s[n]=0;
    BOOLEAN readonly=TextStartsWith(TextOf(status),"returned/");
    if (TextStartsWith(TextOf(s),"getvar:")) {
        const char *q=s+7,*val=NULL;
        CHAR8 token[33];
        if (same(q,"version")) val="0.4";
        else if (same(q,"product")) val="FreedomABL";
        else if (same(q,"version-bootloader")) val="FABL-0.1";
        else if (same(q,"serialno")) val=paired_serial;
        else if (same(q,"fabl-board")) val="TB323FU";
        else if (same(q,"fabl-state")) val=status;
        else if (same(q,"fabl-firmware")) val=platform_summary();
        else if (main_menu && !readonly && same(q,"fabl-boot-options"))
            val=boot_options(gST->RuntimeServices,gBS,&global_var);
        else if (main_menu && !readonly && same(q,"fabl-arm64-inputs")) {
            // One immutable snapshot per menu, even if the host retries.
            static const char *snapshot;
            if (!snapshot) snapshot=arm64_inputs(gST);
            val=snapshot;
        }
        else if (main_menu && !readonly && same(q,"fabl-boot-catalog"))
            val=catalog_reply();
#ifdef FABL_NATIVE_DISK
        else if (readonly && same(q,"fabl-native-disk")) val=freedom_native_report;
        else if (readonly && same(q,"fabl-auth-queue")) val=freedom_deferred_report();
#ifdef FABL_NATIVE_BOOT
        else if (same(q,"fabl-native-mode")) val="boot";
#else
        else if (same(q,"fabl-native-mode")) val="check";
#endif
#else
        else if (readonly && same(q,"fabl-execution")) val=freedom_execution_report();
#ifdef FABL_TB323FU_DEFER_LOG
        else if (readonly && same(q,"fabl-deferred")) val=freedom_deferred_report();
#endif
        else if (readonly && same(q,"fabl-file-stats")) val=freedom_file_stats;
        else if (readonly && same(q,"fabl-disk-context")) val=freedom_disk_context;
#endif
        else if (same(q,"fabl-profile")) val=freedom_profile_id;
        else if (!readonly && same(q,"fabl-nonce") && AsciiStrLen(status)<sizeof requested_focus &&
                 fresh(token)) {
            CopyMem(requested_focus,status,AsciiStrLen(status)+1);
            val=token;
        }
        else if (same(q,"is-userspace")) val="no";
        if (val) answer("OKAY",val,REMOTE_NONE);
        else answer("FAIL","unavailable",REMOTE_NONE);
        return;
    }
    if (readonly || !same(status,requested_focus)) goto bad;
    if (TextStartsWith(TextOf(s),"oem fabl-") && menu_piece(&auth,s+9,n-9,ClockNowMs())) {
        answer("OKAY","fragment",REMOTE_NONE);
        return;
    }
    if (TextStartsWith(TextOf(s),"oem fabl ")) {
        RemoteKey action=menu_accept(&auth,paired_public,s+9,n-9,ClockNowMs());
        if (action && (main_menu || action<REMOTE_ANDROID)) {
            answer("OKAY","accepted",action);
            return;
        }
    }
bad:
    menu_clear(&auth);
    answer("FAIL","unsupported or not paired",REMOTE_NONE);
}

BOOLEAN menu_usb_close(void) {
    if (!started) return TRUE;
    connected=FALSE;
    after_send=REMOTE_NONE;
    menu_clear(&auth);
    // XBL requires Stop exactly once per successful StartEx, before releasing
    // transfer buffers. No callback or transfer may outlive the application.
    if (usb->Stop()!=EFI_SUCCESS) {
        trace("USB_STOP_ERROR");
        return FALSE;
    }
    started=FALSE;
    if (rx) usb->FreeTransferBuffer(rx);
    if (tx) usb->FreeTransferBuffer(tx);
    rx=tx=NULL;
    transmitting=receiving=FALSE;
    trace("USB_STOPPED");
    return TRUE;
}

void menu_usb_open(void) {
    EFI_EVENT ready=NULL;
    if (started || !gBS->CreateEventEx || gBS->CreateEventEx(EVT_NOTIFY_SIGNAL,TPL_CALLBACK,
        initialized,NULL,&controller,&ready)!=EFI_SUCCESS) { trace("USB_EVENT"); return; }
    EFI_STATUS rc=gBS->SignalEvent(ready);
    gBS->CloseEvent(ready);
    if (rc!=EFI_SUCCESS || gBS->LocateProtocol(&function,NULL,(VOID **)&usb)!=EFI_SUCCESS ||
        !usb || !usb->StartEx || !usb->Send || !usb->HandleEvent || !usb->Stop ||
        !usb->AllocateTransferBuffer || !usb->FreeTransferBuffer) {
        trace("USB_PROTOCOL");
        return;
    }
    if (gBS->LocateProtocol(&random_source,NULL,(VOID **)&rng)!=EFI_SUCCESS) {
        rng=NULL;
        trace("USB_NO_RANDOM");
    }
    usb_descriptors();
    if (usb->StartEx(&device)!=EFI_SUCCESS) {trace("USB_START_ERROR");return;}
    started=TRUE;
    if (usb->AllocateTransferBuffer(XFER,&rx)!=EFI_SUCCESS || !rx ||
        usb->AllocateTransferBuffer(XFER,&tx)!=EFI_SUCCESS || !tx) {
        trace("USB_ALLOC");
        menu_usb_close();
        return;
    }
    trace("USB_READY");
}

RemoteKey menu_usb_poll(const char *status,BOOLEAN main_menu) {
    if (!started || !rx || !tx) return REMOTE_NONE;
    for (unsigned i=0;i<12;i++) {
        USB_DEVICE_EVENT msg=UsbDeviceEventNoEvent;
        USB_DEVICE_EVENT_DATA payload={0};
        UINTN size=sizeof payload;
        EFI_STATUS rc=usb->HandleEvent(&msg,&size,&payload);
        if (rc!=EFI_SUCCESS || msg==UsbDeviceEventNoEvent) break;
        if (msg==UsbDeviceEventDeviceStateChange) {
            BOOLEAN online=payload.DeviceState==UsbDeviceStateConnected;
            if (!online || !connected) {
                connected=online;
                receiving=transmitting=FALSE;
                after_send=REMOTE_NONE;
                menu_clear(&auth);
            }
            if (online) {trace("USB_ATTACHED");receive();}
        } else if (msg==UsbDeviceEventTransferNotification && connected) {
            USB_DEVICE_TRANSFER_OUTCOME *ev=&payload.TransferOutcome;
            if (ev->Status==UsbDeviceTransferStatusActive) continue;
            if (ev->EndpointIndex==RX && receiving) {
                receiving=FALSE;
                if (ev->Status==UsbDeviceTransferStatusCompleteOK && ev->BytesCompleted)
                    request(ev->BytesCompleted,status,main_menu);
                else receive();
            } else if (ev->EndpointIndex==TX && transmitting) {
                transmitting=FALSE;
                RemoteKey key=after_send;
                after_send=REMOTE_NONE;
                if (ev->Status==UsbDeviceTransferStatusCompleteOK && key!=REMOTE_NONE &&
                    same(status,requested_focus)) {
                    trace("USB_ACTION");
                    // Re-arm RX on the next pass, after applying the command.
                    return key;
                }
                receive();
            }
        }
    }
    receive();
    return REMOTE_NONE;
}
