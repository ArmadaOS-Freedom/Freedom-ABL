// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Private, per-driver interface. Only the just-started read-only EXT4 driver
// exports it. No handles, log strings or caller arguments leave the driver.
#define FABL_LOAD_STATS_GUID {0xa55e1167,0xe1cb,0x4456,{0x90,0x67,0x0c,0xe4,0x92,0xe1,0x0d,0x03}}
typedef struct {
    UINT32 bytes,first,last;
    UINT16 reads,reports,errors,debug,labels;
    char state;
} LoadStats;

typedef struct {
    VOID (EFIAPI *begin)(VOID);
    BOOLEAN (EFIAPI *end)(LoadStats *);
} LoadObserver;

static inline void describe_load(const LoadStats *s,char out[60]) {
    UINT32 fields[]={s->bytes,s->reads,s->reports,s->errors,s->first,s->last,s->debug,s->labels};
    UINTN n=4;
    out[0]='v';out[1]='1';out[2]='/';out[3]=s->state;
    for (int i=0;i<8;i++) {
        out[n++]='/';
        for (int j=(i==0 || i==4 || i==5)?28:12;j>=0;j-=4)
            out[n++]="0123456789abcdef"[(fields[i]>>j)&15];
    }
    out[n]=0;
}
