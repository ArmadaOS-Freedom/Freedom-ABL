#include "efi/android_state.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static unsigned cases;
#define EXPECT(x) do { if (!(x)) { fprintf(stderr, "failure on %d\n",__LINE__); abort(); } cases++; } while (0)
static const StateSample normal = {
    .boot={UINT64_C(0x77)<<48, UINT64_C(0x80)<<48},
    .abl={UINT64_C(0x1044)<<48, UINT64_C(0x1080)<<48},
    .virtual_ab={2,0xb0,0x0a,0x74,0x56,0,0}, .active=0, .ordinary=1
};

int main(void) {
    StateSample s=normal;
    EXPECT(android_state(NULL)==STOCK_UNKNOWN);
    EXPECT(android_state(&s)==STOCK_NORMAL);
    s.active=1;
    EXPECT(android_state(&s)==STOCK_UNKNOWN);
    s.boot[0]=UINT64_C(0x42)<<48;
    s.boot[1]=UINT64_C(0x3f)<<48;
    s.abl[0]=UINT64_C(0x1040)<<48;
    s.abl[1]=UINT64_C(0x1004)<<48;
    EXPECT(android_state(&s)==STOCK_UNCONFIRMED);
    s.boot[1]=UINT64_C(0x07)<<48;
    EXPECT(android_state(&s)==STOCK_UNCONFIRMED);
    s.boot[1]=UINT64_C(0x77)<<48;
    s.abl[1]=UINT64_C(0x1044)<<48;
    s.virtual_ab[5]=2;
    EXPECT(android_state(&s)==STOCK_MERGING);
    s.virtual_ab[5]=3;
    EXPECT(android_state(&s)==STOCK_MERGING);
    s.virtual_ab[5]=0;
    EXPECT(android_state(&s)==STOCK_NORMAL);
    for(unsigned i=0;i<256;i++){
        s=normal;
        s.virtual_ab[5]=i;
        enum StockState state=android_state(&s);
        EXPECT(state==(i==0 ? STOCK_NORMAL : (i==2 || i==3) ? STOCK_MERGING : STOCK_UNKNOWN));
    }
    for(unsigned i=0;i<64;i++){
        if(i==5 || i==6) continue;
        s=normal;
        s.virtual_ab[i]^=0x80;
        EXPECT(android_state(&s)==STOCK_UNKNOWN);
    }
    s=normal;
    s.virtual_ab[6]=2;
    EXPECT(android_state(&s)==STOCK_UNKNOWN);
    s=normal; s.active=255;
    EXPECT(android_state(&s)==STOCK_UNKNOWN);
    s=normal; s.ordinary=0;
    EXPECT(android_state(&s)==STOCK_UNKNOWN);
    s=normal; s.ordinary=2;
    EXPECT(android_state(&s)==STOCK_UNKNOWN);
    for(unsigned i=0;i<32;i++) {
        s=normal; s.command[i]='x';
        EXPECT(android_state(&s)==STOCK_RECOVERY);
    }
    for(unsigned i=0;i<256;i++){
        s=normal; s.boot[0]=(uint64_t)i<<48;
        if (!(i & 4) || !(i & 64) || (i & 128) || !(i & 3))
            EXPECT(android_state(&s)!=STOCK_NORMAL);
        s=normal; s.abl[0]=(uint64_t)i<<48;
        if (!(i & 4) || !(i & 64) || (i & 128))
            EXPECT(android_state(&s)!=STOCK_NORMAL);
    }
    s=normal; s.abl[1]|=UINT64_C(4)<<48;
    EXPECT(android_state(&s)==STOCK_UNKNOWN);
    s=normal; s.boot[1]|=UINT64_C(4)<<48;
    EXPECT(android_state(&s)==STOCK_UNKNOWN);
    s=normal; s.boot[1]=UINT64_C(0x43)<<48;
    EXPECT(android_state(&s)==STOCK_UNKNOWN);
    s=normal; s.boot[0]=UINT64_C(0x76)<<48;
    s.boot[1]=UINT64_C(0x43)<<48;
    EXPECT(android_state(&s)==STOCK_UNKNOWN);
    printf("Android state: %u checks passed\n",cases);
    return 0;
}
