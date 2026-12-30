// SPDX-License-Identifier: GPL-3.0-or-later
// Physical v0.1 host. This app never chooses an Android slot or reads a boot image.
#include "efi/firmware.h"
#include "View/View.h"
#include "View/Text.h"
#include "Efi/Input.h"
#include "Efi/Display.h"
#include "Efi/SysInfo.h"
#include "Ui/Lang.h"
#include "Ui/Appearance.h"
#include "OpenAblBattery.h"
#include "Base/Print.h"
#include "menu_usb.h"

extern const UINT8 gOablAssetFont[];
extern const UINTN gOablAssetFontSize;
void release_icons(void);
void release_shapes(void);
void release_faces(void);
static APP app;
static DISPLAY display;
static BOOLEAN painted,failed,linux_selected;
EFI_STATUS start_measured_freedom(void);
extern const char freedom_log_line[],freedom_info_line[];

// Retain only static stage labels, never firmware pointers or user options.
static const char *last_linux_stage="LINUX_SELECTED";
#ifndef FABL_NATIVE_DISK
BOOLEAN linux_loader_returned(void) {
    return TextEqStr(TextOf(last_linux_stage),"LOAD_IMAGE") ||
#ifdef FABL_TB323FU_OBSERVE_12
           TextEqStr(TextOf(last_linux_stage),"LOAD_OUT_NULL") ||
           TextEqStr(TextOf(last_linux_stage),"LOAD_OUT_UNCHANGED") ||
           TextEqStr(TextOf(last_linux_stage),"LOAD_OUT_UNEXPECTED");
#else
           TextEqStr(TextOf(last_linux_stage),"BLS_LOAD") ||
           TextEqStr(TextOf(last_linux_stage),"BLS_OUT_NULL") ||
           TextEqStr(TextOf(last_linux_stage),"BLS_OUT_UNCHANGED") ||
           TextEqStr(TextOf(last_linux_stage),"BLS_OUT_UNEXPECTED");
#endif
}
#endif
void linux_trace(const char *s) {
    if (!TextEqStr(TextOf(s),"DTB_RESTORED") && !TextEqStr(TextOf(s),"RESOURCES_RELEASED"))
        last_linux_stage=s;
    trace(s);
}

// Re-enumerate for the read-only result, after releasing the Linux buffers.
// Hand control to the original Android caller even when no computer is attached.
static void report_linux_return(EFI_STATUS code) {
    char state[60]="returned/";
    const char digits[]="0123456789abcdef";
    UINTN k=9;
    for (UINTN n=0;last_linux_stage[n] && k<sizeof(state)-18;n++) state[k++]=last_linux_stage[n];
    state[k++]='/';
    for (int i=15;i>=0;i--) state[k++]=digits[((UINT64)code>>(4*i))&15];
    state[k]=0;
    trace(state);
    menu_usb_open();
    for (unsigned n=0;n<1500;n++) {
        menu_usb_poll(state,FALSE);
        gBS->Stall(10000);
    }
    menu_usb_close();
}

static UINT32 clock_ms(void) { return (UINT32)ClockNowMs(); }

static void present(const UINT32 *src,UINT32 stride,UINT32 x,UINT32 y,UINT32 w,UINT32 h) {
    EFI_GRAPHICS_OUTPUT_PROTOCOL *g=display.Gop;
    if (!src || !w || !h || w>stride || w>display.W || h>display.H ||
        x>display.W-w || y>display.H-h || !g->Mode || !g->Mode->Info ||
        g->Mode->Info->HorizontalResolution!=display.W ||
        g->Mode->Info->VerticalResolution!=display.H ||
        g->Blt(g,(VOID *)src,EfiBltBufferToVideo,0,0,x,y,w,h,(UINTN)stride*4)!=EFI_SUCCESS) {
        failed=TRUE;
        return;
    }
    painted=TRUE;
}

static void take(CHAR8 *out,UINTN size,CHAR8 *text) {
    if (text) {
        AsciiStrCopy(out,size,text);
        FreePool(text);
    }
}

// Use an already open GLINK only. Never reconnect or change charging state.
static void sample_battery(void) {
    static EFI_GUID guid={0x7429eb07,0xf2e3,0x4a6b,{0xaa,0x96,0xc9,0x09,0xcd,0x95,0x6e,0xf7}};
    OPENABL_BATTERY_V7 *p=NULL;
    OPENABL_BATTERY_NATIVE_STATUS raw={0};
    OPENABL_BATTERY_LINK_STATUS link={0};
    UINT32 count=0;
    if (gBS->LocateProtocol(&guid,NULL,(VOID **)&p)!=EFI_SUCCESS || !p ||
        p->Revision!=OPENABL_BATTERY_REVISION_V1000C ||
        !p->LinkStatus || !p->GetBatteryCount || !p->GetBatteryStatus ||
        p->LinkStatus(&link)!=EFI_SUCCESS || !link.IsPMICChannelOpen ||
        p->GetBatteryCount(&count)!=EFI_SUCCESS || !count ||
        p->GetBatteryStatus(0,&raw)!=EFI_SUCCESS || raw.StateOfCharge>100) return;
    BATTERY_VIEW battery={.Known=TRUE,.Percent=raw.StateOfCharge,
        .Charging=(raw.PowerState & OPENABL_MENU_BATTERY_CHARGING)!=0};
    AppSetBattery(&app,&battery);
}

static void requested_reset(COMMAND c) {
    if (!gRT || !gRT->ResetSystem) return;
    if (c.Kind==COMMAND_POWER_OFF) {
        gRT->ResetSystem(EfiResetShutdown,EFI_SUCCESS,0,NULL);
    } else if (c.Arg==REBOOT_EDL) {
        gRT->ResetSystem(EfiResetPlatformSpecific,EFI_SUCCESS,sizeof(L"EDL"),L"EDL");
    } else if (c.Arg==REBOOT_NORMAL || c.Arg==REBOOT_RECOVERY || c.Arg==REBOOT_LOADER) {
        struct { CHAR16 key[12]; UINT8 reason; } data={L"RESET_PARAM",0};
        _Static_assert(sizeof data==26,"Qualcomm reset ABI");
        if (c.Arg==REBOOT_RECOVERY) data.reason=1;
        if (c.Arg==REBOOT_LOADER) data.reason=2;
        gRT->ResetSystem(EfiResetCold,data.reason?EFI_INVALID_PARAMETER:EFI_SUCCESS,
                         sizeof data,&data);
    }
}

// TRUE means return to the caller. No BCB, GPT, misc or boot writes.
static BOOLEAN command(COMMAND c) {
    static const CHAR8 *const log[]={
        "FreedomABL v0.1 / TB323FU", "OEM ABL -> efisp -> FABL.EFI",
        "Android: return to OEM", freedom_log_line
    };
    static TEXT_LINE rows[]={{"Model","TB323FU"},{"FABL","0.1"},
        {"Android","OEM ABL"},{"Linux",""}};
    switch (c.Kind) {
    case COMMAND_NONE:
    case COMMAND_SAVE_SETTINGS: break; // Session-only during bring-up.
    case COMMAND_BOOT:
    case COMMAND_BOOT_ENTRY:
        if (c.Kind==COMMAND_BOOT) {
            linux_selected=app.Settings.BootMode==BOOT_MODE_LINUX;
            if (linux_selected || app.Settings.BootMode==BOOT_MODE_ANDROID) return TRUE;
        }
        AppOnBootResult(&app,FALSE,BOOT_ERROR_NO_IMAGE,NULL);
        break;
    case COMMAND_LOG: AppOnLog(&app,log,sizeof log/sizeof log[0]); break;
    case COMMAND_DEVICE_INFO:
        SPrint(rows[3].Value,sizeof rows[3].Value,"%s",freedom_info_line);
        AppOnDeviceInfo(&app,rows,sizeof rows/sizeof rows[0]);
        break;
    case COMMAND_SAVE_APPEARANCE:
        if (!AppearanceSave(app.DayTheme)) AppOnFailed(&app,gStrings->ThemeNotSaved);
        break;
    case COMMAND_POWER_OFF:
    case COMMAND_REBOOT:
        if (!menu_usb_close()) {AppOnFailed(&app,"USB stop failed");break;}
        requested_reset(c);
        AppOnFailed(&app,gStrings->AblActionFailed);
        break;
    default:
        AppOnFailed(&app,"Unavailable in this trial");
        break;
    }
    return FALSE;
}

static const char *focus_label(void) {
    switch (app.FocusItem) {
    case ITEM_START: return "android";
    case ITEM_START_LINUX: return "linux";
    case ITEM_RESTART_LOADER: return "loader";
    case ITEM_RECOVERY: return "recovery";
    case ITEM_EDL: return "edl";
    case ITEM_LANGUAGE: return "language";
    case ITEM_APPEARANCE: return "appearance";
    case ITEM_ABL_MODE: return "verbosity";
    case ITEM_ALT_VOLUME_UP: return "volume-up";
    case ITEM_REVERSE_VOLUME: return "reverse-volume";
    case ITEM_ROTATION: return "rotation";
    case ITEM_CHARGING: return "charging";
    case ITEM_LOG: return "log";
    case ITEM_DEVICE_INFO: return "device-info";
    case ITEM_POWER_OFF: return "power-off";
    default: return "other";
    }
}

static const char *menu_state(void) {
    static char state[58];
    const char *name="screen";
    unsigned item=(unsigned)app.Screen;
    switch (app.Screen) {
    case SCREEN_MENU:
        SPrint(state,sizeof state,"menu/%s/%u/%s",focus_label(),(unsigned)app.FocusItem,
               app.DayTheme?"day":"night");
        return state;
    case SCREEN_CONFIRM:
        SPrint(state,sizeof state,"confirm/%s/%s",app.Confirm==CONFIRM_EDL?"edl":"other",
               app.ConfirmYes?"yes":"no");
        return state;
    case SCREEN_LANGUAGES: name="language";item=app.LanguageList.Focus;break;
    case SCREEN_LINES: name="lines";item=app.InfoList.Focus;break;
    case SCREEN_ERROR: name="error";item=(unsigned)app.Error;break;
    case SCREEN_MODELS: name="models";item=app.ModelList.Focus;break;
    default: break;
    }
    SPrint(state,sizeof state,"%s/%u",name,item);
    return state;
}

static BOOLEAN remote_input(RemoteKey key) {
    INPUT input=INPUT_SELECT;
    if (key==REMOTE_UP) input=INPUT_UP;
    else if (key==REMOTE_DOWN) input=INPUT_DOWN;
    else if (key==REMOTE_BACK) input=INPUT_BACK;
    else if (key!=REMOTE_SELECT) {
        if (app.Screen!=SCREEN_MENU) return FALSE;
        switch (key) {
        case REMOTE_ANDROID: app.FocusItem=ITEM_START;break;
        case REMOTE_LINUX: app.FocusItem=ITEM_START_LINUX;break;
        case REMOTE_EDL_PAGE: app.FocusItem=ITEM_EDL;break;
        case REMOTE_LOADER_PAGE: app.FocusItem=ITEM_RESTART_LOADER;app.Dirty=TRUE;return FALSE;
        case REMOTE_RECOVERY_PAGE: app.FocusItem=ITEM_RECOVERY;app.Dirty=TRUE;return FALSE;
        default: return FALSE;
        }
    }
    return command(AppInput(&app,input));
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image,EFI_SYSTEM_TABLE *st) {
    if (!image || !st || !st->BootServices) return EFI_INVALID_PARAMETER;
    UefiInit(image,st);
    EFI_LOADED_IMAGE_PROTOCOL *self=GetProtocol(image,&gEfiLoadedImageProtocolGuid);
    if (!self || self->SystemTable!=st || !self->ParentHandle || self->ParentHandle==image ||
        self->LoadOptionsSize!=sizeof(Handoff) || !self->LoadOptions) return EFI_UNSUPPORTED;
    Handoff in;
    CopyMem(&in,self->LoadOptions,sizeof in);
    if (!in.request.board_matches || in.request.stock!=STOCK_NORMAL ||
        !st->ConIn || !st->ConIn->ReadKeyStroke || !st->ConIn->Reset) return EFI_UNSUPPORTED;
    if (DisplayOpen(&display)!=EFI_SUCCESS || !display.Gop || !display.Gop->Blt ||
        display.W<480 || display.H<480 || display.W>4096 || display.H>4096 ||
        display.W*display.H>6553600) return EFI_UNSUPPORTED;

    EFI_EVENT timers[2]={NULL,NULL};
    INPUT_KEYS keys=InputKeysNew();
    INPUT_EVENTS events={0};
    EFI_STATUS rc=EFI_DEVICE_ERROR;
    SETTINGS settings;
    SettingsDefault(&settings);
    settings.Language=LANG_ZH_HANS;
    settings.BootMode=BOOT_MODE_ANDROID;
    settings.ModelRotation=display.H>display.W?90:0;
    settings.ModelRotationKnown=TRUE;
    AsciiStrCopy(settings.Model,sizeof settings.Model,"TB323FU");
    SETTINGS_CAPS caps={.Android=TRUE,.DeviceInfo=TRUE,.Log=TRUE};
    DEVICE_INFO info={.SdCardUnchecked=TRUE};
    take(info.Firmware,sizeof info.Firmware,Utf16ToStr(st->FirmwareVendor));
    take(info.Soc,sizeof info.Soc,SysInfoSoc());
    take(info.Ram,sizeof info.Ram,SysInfoRam());
    take(info.Storage,sizeof info.Storage,SysInfoStorage());
    PANEL panel={.W=display.W,.H=display.H,.Now=clock_ms,.Present=present};
    UINT32 *saved=AllocatePool(display.W*display.H*4);
    if (saved && display.Gop->Blt(display.Gop,(VOID *)saved,EfiBltVideoToBltBuffer,
                                   0,0,0,0,display.W,display.H,display.W*4)!=EFI_SUCCESS) {
        FreePool(saved);
        saved=NULL;
    }
    if (!ViewInit(&panel,gOablAssetFont,gOablAssetFontSize)) goto done;
    AppInit(&app,&settings,&caps,&info,SCHEME_HANDHELD,MENU_VERSION);
    AppSetPhysicalSize(&app,display.W,display.H);
    app.DayTheme=AppearanceLoad();
    AppStart(&app,ClockNowMs());
    sample_battery();
    InputKeysHeldAtStart(&keys,ClockNowMs());
    for (UINTN i=0;i<2;i++)
        if (gBS->CreateEvent(EVT_TIMER,0,NULL,NULL,&timers[i])!=EFI_SUCCESS) goto done;
    // Inactivity returns to Android and never confirms a pending menu action.
    if (gBS->SetTimer(timers[0],TimerRelative,450000000)!=EFI_SUCCESS ||
        gBS->SetTimer(timers[1],TimerPeriodic,100000)!=EFI_SUCCESS) goto done;
    UINT16 rotation=AppDesiredRotation(&app);
    ViewRotate(rotation);
    ViewSync(&app);
    ViewSettle();
    ViewRedraw(TRUE);
    if (!painted || failed) goto done;
    menu_usb_open();
    for (;;) {
        UINTN which;
        if (gBS->WaitForEvent(2,timers,&which)!=EFI_SUCCESS) break;
        if (which==0) { rc=EFI_TIMEOUT;break; }
        UINT64 now=ClockNowMs();
        RemoteKey remote=menu_usb_poll(menu_state(),app.Screen==SCREEN_MENU);
        if (remote!=REMOTE_NONE) {
            if (gBS->SetTimer(timers[0],TimerRelative,450000000)!=EFI_SUCCESS) break;
            if (remote_input(remote)) {rc=EFI_SUCCESS;goto done;}
        }
        keys.Reverse=app.Settings.ReverseVolume;
        events.Count=0;
        InputKeysPoll(&keys,now,&events);
        if (events.Count && gBS->SetTimer(timers[0],TimerRelative,450000000)!=EFI_SUCCESS) break;
        for (UINTN i=0;i<events.Count;i++) {
            if (command(AppInput(&app,events.Items[i]))) {rc=EFI_SUCCESS;goto done;}
        }
        if (command(AppTick(&app,now))) {rc=EFI_SUCCESS;break;}
        UINT16 want=AppDesiredRotation(&app);
        if (want!=rotation) {
            rotation=want;
            ViewRotate(rotation);
            app.Dirty=TRUE;
        }
        if (app.Dirty) ViewSync(&app);
        ViewRun();
        if (failed) break;
    }
done:
    if (!menu_usb_close()) failed=TRUE;
    for (UINTN i=0;i<2;i++)
        if (timers[i] && gBS->CloseEvent(timers[i])!=EFI_SUCCESS) failed=TRUE;
    VecFree(&events);
    ViewDone();
    TextFontsReset();
    release_shapes();release_icons();release_faces();
    if (painted && saved) present(saved,display.W,0,0,display.W,display.H);
    FreePool(saved);
    if (!failed && rc==EFI_SUCCESS && linux_selected) {
        trace("LINUX_SELECTED");
        EFI_STATUS child=start_measured_freedom();
        trace(child==EFI_SUCCESS ? "LINUX_EXITED" : "LINUX_FAILED");
        report_linux_return(child);
        // The parent resumes Android on any return from the Linux selection.
        return EFI_ABORTED;
    }
    return failed?EFI_DEVICE_ERROR:rc;
}
