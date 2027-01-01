// SPDX-License-Identifier: GPL-3.0-or-later
#include "firmware.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "boot_catalog.h"

#define CHECK(x) do {if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static EFI_GUID global={0x8be4df61,0x93ca,0x11d2,{0xaa,0x0d,0,0xe0,0x98,0x03,0x2b,0x8c}};
static Binding test_volume={.id={2,7,22,8},.start=127,.blocks=4096};
static const char key12[]="/boot/ostree/test/vmlinuz-12",key13[]="/boot/ostree/test/vmlinuz-13";
static EFI_RUNTIME_SERVICES rt;
static UINT8 entry[192];
static UINTN used;
static UINTN round_index,reads;
static const CHAR16 *names[12];
static UINTN other;
static EFI_STATUS read_result,end_result;
static int no_nul,slow;
static EFI_STATUS EFIAPI next(UINTN *len,CHAR16 *name,EFI_GUID *g){
    CHECK(*len>=128);
    if (!round_index) CHECK(!name[0]);
    if (no_nul){memset(name,65,*len);return EFI_SUCCESS;}
    if (slow){name[0]='x';name[1]=(CHAR16)(++round_index);name[2]=0;*len=6;return EFI_SUCCESS;}
    CHECK(round_index<12);
    const CHAR16 *s=names[round_index];
    if (!s) return end_result;
    *g=global;
    if (++round_index==other) g->Data1^=4;
    UINTN i=0;do {name[i]=s[i];}while (s[i++]);
    *len=i*sizeof(CHAR16);
    return EFI_SUCCESS;
}
static EFI_STATUS EFIAPI get(CHAR16 *name,EFI_GUID *g,UINT32 *attrs,UINTN *len,VOID *data){
    CHECK(!memcmp(&global,g,sizeof global) && name[0]=='B' && name[4]=='0' && !name[8]);
    CHECK(*len>=used && data && !attrs);
    reads++;
    if(read_result!=EFI_SUCCESS)return read_result;
    memcpy(data,entry,used);*len=used;return EFI_SUCCESS;
}
static void fixture(const char *filename){
    memset(entry,0,sizeof entry);
    entry[0]=1;
    UINT8 *hd=entry+8;
    hd[0]=4;hd[1]=1;hd[2]=42;hd[4]=3;hd[8]=127;hd[17]=16;
    memcpy(hd+24,test_volume.id,16);hd[40]=hd[41]=2;
    UINT8 *node=hd+42;
    node[0]=4;node[1]=4;node[2]=(UINT8)(6+2*strlen(filename));
    for (UINTN i=0;filename[i];i++)node[4+i*2]=filename[i]=='/'?'\\':filename[i];
    memcpy(node+node[2],"\x7f\xff\x04\x00",4);
    entry[4]=(UINT8)(42+node[2]+4);used=entry[4]+8;
    // Extra bytes are not part of the file path.
    memcpy(entry+used,"ignore-me",9);used+=9;
}
static void reset(void){
    memset(names,0,sizeof names);
    names[0]=L"SetupMode";names[1]=L"SecureBoot";names[2]=L"Boot000A";
    round_index=reads=other=0;no_nul=slow=0;
    read_result=EFI_SUCCESS;end_result=EFI_NOT_FOUND;
    rt.GetNextVariableName=next;rt.GetVariable=get;
    fixture(key12);
}
static void expect(const char *want,UINTN num){
    char reply[32];
    boot_catalog(&rt,&global,&test_volume,key12,key13,reply);
    if(strcmp(reply,want))fprintf(stderr,"got %s want %s\n",reply,want);
    CHECK(!strcmp(reply,want) && reads==num);
}
int main(void){
    reset();expect("v1/E/3/01/01/01/1",1);
    reset();fixture(key13);expect("v1/E/3/01/01/01/2",1);
    reset();fixture(key12+5);expect("v1/E/3/01/01/01/1",1);
    reset();names[2]=NULL;expect("v1/E/3/00/00/00/0",0);
    reset();names[0]=NULL;expect("v1/E/0/00/00/00/0",0);
    reset();other=3;expect("v1/E/3/00/00/00/0",0);
    reset();names[2]=L"BootFFFFz";names[3]=L"Boot0G00";names[4]=L"BootNext";
    names[5]=L"db";names[6]=L"BootCurrent";names[7]=L"Key0000";expect("v1/E/3/00/00/00/0",0);
    reset();entry[0]=0;expect("v1/E/3/01/00/00/0",1);
    reset();entry[1]=1;expect("v1/E/3/01/00/00/0",1);
    reset();entry[8+24]^=1;expect("v1/E/3/01/01/00/0",1);
    reset();entry[8+8]^=1;expect("v1/E/3/01/01/00/0",1);
    reset();entry[8+16]^=1;expect("v1/E/3/01/01/00/0",1);
    reset();fixture("/boot/ostree/test/vmlinuz-123");expect("v1/E/3/01/01/01/0",1);
    reset();names[3]=L"Boot000B";expect("v1/E/3/02/02/02/1",2);
    reset();names[3]=L"Boot000A";expect("v1/D/3/01/01/01/1",1);
    reset();entry[4]=254;expect("v1/F/3/01/00/00/0",1);
    reset();entry[10]=0;expect("v1/F/3/01/00/00/0",1);
    reset();entry[52]=5;expect("v1/F/3/01/00/00/0",1);
    reset();entry[used-13]=1;expect("v1/F/3/01/00/00/0",1);
    reset();used=5;expect("v1/F/3/01/00/00/0",1);
    reset();rt.GetNextVariableName=NULL;expect("v1/U/0/00/00/00/0",0);
    reset();end_result=EFI_DEVICE_ERROR;expect("v1/R/3/01/01/01/1",1);
    reset();read_result=EFI_BUFFER_TOO_SMALL;expect("v1/M/3/01/00/00/0",1);
    reset();read_result=EFI_NOT_FOUND;expect("v1/R/3/01/00/00/0",1);
    reset();no_nul=1;expect("v1/F/0/00/00/00/0",0);
    reset();slow=1;expect("v1/L/0/00/00/00/0",0);CHECK(round_index<=257);
    puts("PASS 26 read-only boot catalog cases");
    return 0;
}
