#include "android_state.h"

// Qualcomm PartitionTableUpdate.h defines these attributes at bits 48..55.
enum { PRIORITY=3, ACTIVE=4, SUCCESSFUL=64, UNBOOTABLE=128 };
enum { VAB_NONE=0, VAB_SNAPSHOTTED=2, VAB_MERGING=3 };

enum StockState android_state(const StateSample *s) {
    if (!s || s->ordinary!=1 || s->active>1) return STOCK_UNKNOWN;
    for (unsigned i=0;i<sizeof s->command;i++)
        if (s->command[i]) return STOCK_RECOVERY;
    unsigned a=s->active, b=a^1;
    uint8_t current=s->boot[a]>>48, previous=s->boot[b]>>48;
    uint8_t loader=s->abl[a]>>48, other=s->abl[b]>>48;
    // Current slot comes from the platform. Never nominate a slot from priority.
    if (!(current&ACTIVE) || !(loader&ACTIVE) || (current&UNBOOTABLE) ||
        (loader&UNBOOTABLE) || (previous&ACTIVE) || (other&ACTIVE)) return STOCK_UNKNOWN;
    if (!(current&SUCCESSFUL)) return STOCK_UNCONFIRMED;
    if (!(loader&SUCCESSFUL) || !(current&PRIORITY) ||
        (!(previous&UNBOOTABLE) && (previous&PRIORITY)>=(current&PRIORITY))) return STOCK_UNKNOWN;

    // AOSP misc_virtual_ab_message v2, little-endian. Future layouts require review.
    const uint8_t *v=s->virtual_ab;
    if (v[0]!=2 || v[1]!=0xb0 || v[2]!=0x0a || v[3]!=0x74 ||
        v[4]!=0x56 || v[6]>1) return STOCK_UNKNOWN;
    for (unsigned i=7;i<sizeof s->virtual_ab;i++) if (v[i]) return STOCK_UNKNOWN;
    if (v[5]==VAB_SNAPSHOTTED || v[5]==VAB_MERGING) return STOCK_MERGING;
    return v[5]==VAB_NONE ? STOCK_NORMAL : STOCK_UNKNOWN;
}
