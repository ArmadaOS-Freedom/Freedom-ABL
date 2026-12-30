// SPDX-License-Identifier: GPL-3.0-only
// Entered only after successful ExitBootServices. Firmware mappings are 1:1.
// x0=Image, x1=DT, x2=Image extent, x3=initrd, x4=initrd + DT extent.
.text
.p2align 4
.global fabl_enter_linux
fabl_enter_linux:
    msr daifset, #0xf
    mrs x5, ctr_el0
    ubfx x5, x5, #16, #4
    mov x6, #4
    lsl x5, x6, x5
    mov x6, x0
    add x7, x0, x2
1:  dc cvac, x6
    add x6, x6, x5
    cmp x6, x7
    b.lo 1b
    mov x6, x3
    add x7, x3, x4
2:  dc cvac, x6
    add x6, x6, x5
    cmp x6, x7
    b.lo 2b
    dsb sy
    ic iallu
    dsb sy
    isb
    // No stack or data references after switching to the ARM64 boot state.
    mov x2, xzr
    mov x5, #0x1005
    mrs x6, CurrentEL
    cmp x6, #8
    b.eq 3f
    mrs x7, sctlr_el1
    bic x7, x7, x5
    msr sctlr_el1, x7
    isb
    b arm64_boot_linux
3:  mrs x7, sctlr_el2
    bic x7, x7, x5
    msr sctlr_el2, x7
    isb
    b arm64_boot_linux
