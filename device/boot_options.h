// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Protocol/BootManagerPolicy.h>

// Check sizes only. Do not read Boot#### descriptions, device paths or arguments.
static char option_present(EFI_RUNTIME_SERVICES *rt,EFI_GUID *global,CHAR16 *name,UINTN width) {
    if (!rt || !rt->GetVariable) return '?';
    UINTN size=0;
    EFI_STATUS rc=rt->GetVariable(name,global,NULL,&size,NULL);
    if (rc==EFI_NOT_FOUND) return '-';
    if (rc!=EFI_BUFFER_TOO_SMALL || !size) return '?';
    if (width) return size==width?'1':'?';
    // BootOrder is an array of UINT16.
    return size%sizeof(UINT16)==0?'1':'?';
}

static char firmware_ui(EFI_RUNTIME_SERVICES *rt,EFI_GUID *global) {
    if (!rt || !rt->GetVariable) return '?';
    UINT64 flags=0;
    UINTN size=sizeof flags;
    EFI_STATUS rc=rt->GetVariable(L"OsIndicationsSupported",global,NULL,&size,&flags);
    if (rc==EFI_NOT_FOUND) return '-';
    if (rc!=EFI_SUCCESS || size!=sizeof flags) return '?';
    return (flags&1)?'1':'0';
}

static char option_provider(EFI_BOOT_SERVICES *bs,EFI_GUID *id) {
    if (!bs || !bs->LocateProtocol) return '?';
    VOID *provider=NULL;
    EFI_STATUS rc=bs->LocateProtocol(id,NULL,&provider);
    if (rc==EFI_NOT_FOUND) return '-';
    return rc==EFI_SUCCESS && provider?'1':'?';
}

// Presence alone is not evidence of an authorized Linux handoff. The GBL
// boot-control GUID matches efi/gbl_control.c. Never consume a one-shot mode.
static const char *boot_options(EFI_RUNTIME_SERVICES *rt,EFI_BOOT_SERVICES *bs,EFI_GUID *global) {
    static EFI_GUID policy=EFI_BOOT_MANAGER_POLICY_PROTOCOL_GUID;
    static EFI_GUID control={0xd382db1b,0x9ac2,0x11f0,{0x84,0xc7,0x04,0x7b,0xcb,0xa9,0x60,0x19}};
    static char result[]="v1/----/-/--";
    result[3]=option_present(rt,global,L"BootCurrent",sizeof(UINT16));
    result[4]=option_present(rt,global,L"BootNext",sizeof(UINT16));
    result[5]=option_present(rt,global,L"BootOrder",0);
    result[6]=option_present(rt,global,L"BootOptionSupport",sizeof(UINT32));
    result[8]=firmware_ui(rt,global);
    result[10]=option_provider(bs,&policy);
    result[11]=option_provider(bs,&control);
    return result;
}
