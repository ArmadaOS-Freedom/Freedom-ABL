// SPDX-License-Identifier: GPL-3.0-or-later
// UEFI Image Execution Information Table on AArch64. Records are packed.
// Return a label only for an appended entry with the exact full device path.
// Neither the optional signature list nor the friendly name goes to USB.
#pragma once
#define EXEC_MAX_BYTES (1024u * 1024u)
#define EXEC_MAX_ENTRIES 1024u

typedef struct {
    const UINT8 *bytes;
    UINTN size;
    BOOLEAN present;
} ExecTable;

static UINT32 exec_word(const UINT8 *p) {
    return (UINT32)p[0] | (UINT32)p[1]<<8 | (UINT32)p[2]<<16 | (UINT32)p[3]<<24;
}

static int exec_count(ExecTable t) {
    if (!t.present) return 0;
    if (!t.bytes || t.size<8 || exec_word(t.bytes+4) ||
        exec_word(t.bytes)>EXEC_MAX_ENTRIES) return -1;
    return (int)exec_word(t.bytes);
}

static const char *exec_action(UINT32 action) {
    // Bit 3 denotes EFI_IMAGE_EXECUTION_INITIALIZED, not an auth result.
    static const char *const labels[]={
        "untested","sig_failed","sig_passed","sig_not_found","sig_found","policy_failed"
    };
    if (action & ~15u || (action & 7u)>5u) return "other_action";
    return labels[action & 7u];
}

static const char *exec_compare(int previous,ExecTable t,const UINT8 *path,UINTN length) {
    if (!t.present) return "no_table";
    int count=exec_count(t);
    if (previous<0 || count<previous) return "indeterminate";
    if (count==previous) return "no_new";
    if (!path || !length) return "no_path";
    UINTN end=t.size<EXEC_MAX_BYTES?t.size:EXEC_MAX_BYTES;
    UINTN at=8;
    const char *result=NULL;
    for (int i=0;i<count;i++) {
        if (end-at<8) return "invalid";
        const UINT8 *p=t.bytes+at;
        UINTN n=exec_word(p+4);
        if (n<14 || n>end-at) return "invalid";
        at+=n;
        if (i<previous) continue;
        UINTN k=8;
        while (n-k>=2 && (p[k] || p[k+1])) k+=2;
        if (n-k<6) return "invalid";
        k+=2;
        if (length>n-k || CompareMem(p+k,path,length)!=0) continue;
        if (result) return "multiple";
        result=exec_action(exec_word(p));
    }
    return result?result:"unmatched";
}
