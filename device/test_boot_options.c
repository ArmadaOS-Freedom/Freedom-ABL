// SPDX-License-Identifier: GPL-3.0-or-later
// A firmware variable size query must not fetch or export any boot option data.
#include "firmware.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "boot_options.h"

#define CHECK(x) do { if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);exit(1);} } while (0)
static EFI_GUID global={0x8be4df61,0x93ca,0x11d2,{0xaa,0x0d,0,0xe0,0x98,0x03,0x2b,0x8c}};
static EFI_GUID ids[]={
    {0xfedf8e0c,0xe147,0x11e3,{0x99,0x03,0xb8,0xe8,0x56,0x2c,0xba,0xfa}},
    {0xd382db1b,0x9ac2,0x11f0,{0x84,0xc7,0x04,0x7b,0xcb,0xa9,0x60,0x19}}
};
static const CHAR16 *names[]={L"BootCurrent",L"BootNext",L"BootOrder",
                              L"BootOptionSupport",L"OsIndicationsSupported"};
static UINTN sizes[]={2,2,6,4,8};
static UINT64 ui;
static int missing,errors,seen,null_interface;

static EFI_STATUS EFIAPI query(CHAR16 *name,EFI_GUID *vendor,UINT32 *attr,UINTN *len,VOID *data) {
    CHECK(name && vendor && len && !attr && !memcmp(vendor,&global,sizeof global));
    int i=0;
    for (;i<5;i++) {
        int j=0;
        while (name[j] && name[j]==names[i][j]) j++;
        if (!name[j] && !names[i][j]) break;
    }
    CHECK(i<5 && !(seen&(1<<i)));
    seen|=1<<i;
    if (i<4) CHECK(!*len && !data);
    else CHECK(*len==sizeof ui && data);
    if (missing&(1<<i)) return EFI_NOT_FOUND;
    if (errors&(1<<i)) return EFI_DEVICE_ERROR;
    *len=sizes[i];
    if (i<4) return EFI_BUFFER_TOO_SMALL;
    memcpy(data,&ui,sizeof ui);
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI find(EFI_GUID *id,VOID *registration,VOID **protocol) {
    CHECK(id && !registration && protocol);
    int i=!memcmp(id,&ids[0],sizeof *id)?5:6;
    CHECK(!memcmp(id,&ids[i-5],sizeof *id) && !(seen&(1<<i)));
    seen|=1<<i;
    if (missing&(1<<i)) return EFI_NOT_FOUND;
    if (errors&(1<<i)) return EFI_DEVICE_ERROR;
    *protocol=null_interface?NULL:&seen;
    return EFI_SUCCESS;
}

int main(void) {
    EFI_RUNTIME_SERVICES rt={.GetVariable=query};
    EFI_BOOT_SERVICES bs={.LocateProtocol=find};
    CHECK(!strcmp(boot_options(NULL,NULL,&global),"v1/????" "/?/??"));
    const char *want[]={"v1/1111/1/11","v1/1111/0/11","v1/----/-/--",
                        "v1/????" "/?/??","v1/1-?1/0/-1","v1/????" "/?/??"};
    for (int i=0;i<6;i++) {
        seen=0;
        ui=i?2:1;
        missing=i==2?127:i==4?34:0;
        errors=i==3?127:i==4?4:0;
        if (i==5) {
            sizes[0]=4; sizes[1]=1; sizes[2]=3; sizes[3]=0; sizes[4]=4;
            null_interface=1;
        }
        CHECK(!strcmp(boot_options(&rt,&bs,&global),want[i]) && seen==127);
    }
    puts("Boot options 7/7, no writes or target protocol calls");
}
