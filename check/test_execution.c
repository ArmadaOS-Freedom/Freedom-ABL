// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
typedef uint8_t UINT8;
typedef uint32_t UINT32;
typedef size_t UINTN;
typedef int BOOLEAN;
#define CompareMem memcmp
#include "image_report.h"

int main(void) {
    // Synthetic name, file node, end node and padding. Start unaligned.
    UINT8 path[]={4,4,8,0,'K',0,0,0,127,255,4,0};
    UINT8 raw[65]={0}, *p=raw+1;
    p[0]=1;
    p[8]=5;
    p[12]=27;
    p[16]='X';
    memcpy(p+20,path,sizeof path);
    ExecTable t={p,35,1};
    #define want(s) assert(!strcmp(exec_compare(prior,t,path,sizeof path),s))
    int prior=0;
    t.present=0;want("no_table");
    t.present=1;want("policy_failed");
    assert(!strcmp(exec_compare(0,t,NULL,0),"no_path"));
    prior=1;want("no_new");
    prior=2;want("indeterminate");
    prior=0;
    p[8]=9;want("sig_failed");
    p[8]=3;want("sig_not_found");
    p[8]=4;want("sig_found");
    p[8]=2;want("sig_passed");
    p[8]=0;want("untested");
    p[8]=255;want("other_action");
    p[8]=5;
    for (UINTN i=0;i<sizeof path;i++) {
        p[20+i]^=1;want("unmatched");p[20+i]^=1;
    }
    for (UINTN i=0;i<35;i++) {
        t.size=i;
        assert(strcmp(exec_compare(0,t,path,sizeof path),"policy_failed"));
    }
    t.size=35;
    p[12]=0;want("invalid");
    p[12]=27;p[15]=128;want("invalid");p[15]=0;
    p[4]=1;want("indeterminate");p[4]=0;
    p[1]=5;want("indeterminate");p[1]=0;
    p[0]=2;t.size=62;
    memcpy(p+35,p+8,27);
    want("multiple");
    prior=1;want("policy_failed");
    p[47]^=1;want("unmatched");
    memset(p+43,0xab,19);want("invalid");
    puts("PASS IEIT bounded records, full path, stale/ambiguous and action labels");
    return 0;
}
