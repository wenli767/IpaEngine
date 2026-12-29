// SPDX-License-Identifier: GPL-3.0-or-later
// Position-independent template copied into a near branch island after first FJCVTZS trap.
// Only local PC-relative loads/branches appear here. All absolute pointers are patched
// into literal words before the branch at the original instruction is published.
.text
.balign 16
.global idroid_jscvt_template_begin
idroid_jscvt_template_begin:
    // 128-byte Darwin guest red zone [old SP-128, old SP) must remain untouched.
    // 416 bytes of private frame plus 128 bytes of separation = 544 bytes.
    sub sp, sp, #544
    stp x0, x1, [sp, #128]
    stp x2, x3, [sp, #144]
    stp x4, x5, [sp, #160]
    stp x6, x7, [sp, #176]
    stp x8, x9, [sp, #192]
    stp x10, x11, [sp, #208]
    stp x12, x13, [sp, #224]
    stp x14, x15, [sp, #240]
    stp x16, x17, [sp, #256]
    stp x18, x19, [sp, #272]
    stp x20, x21, [sp, #288]
    stp x22, x23, [sp, #304]
    stp x24, x25, [sp, #320]
    stp x26, x27, [sp, #336]
    stp x28, x29, [sp, #352]
    str x30, [sp, #368]
    mrs x0, nzcv
    str x0, [sp, #376]
    mrs x0, fpsr
    str x0, [sp, #384]
    mrs x0, fpcr
    str x0, [sp, #392]
.global idroid_jscvt_template_fmov
idroid_jscvt_template_fmov:
    fmov x2, d0  // the source Dn is inserted by the site emitter
    str x2, [sp, #400]
    add x0, sp, #128
    ldr w1, idroid_jscvt_template_insn
    ldr x16, idroid_jscvt_template_helper
    blr x16
    cbz w0, .Ljscvt_fallback
    // Normal completion: restored GPR/Q state, updated NZCV/FPSR.
.Ljscvt_success:
    ldr x0, [sp, #376]
    msr nzcv, x0
    ldr x0, [sp, #384]
    msr fpsr, x0
    ldr x0, [sp, #392]
    msr fpcr, x0
    ldp x0, x1, [sp, #128]
    ldp x2, x3, [sp, #144]
    ldp x4, x5, [sp, #160]
    ldp x6, x7, [sp, #176]
    ldp x8, x9, [sp, #192]
    ldp x10, x11, [sp, #208]
    ldp x12, x13, [sp, #224]
    ldp x14, x15, [sp, #240]
    ldp x16, x17, [sp, #256]
    ldp x18, x19, [sp, #272]
    ldp x20, x21, [sp, #288]
    ldp x22, x23, [sp, #304]
    ldp x24, x25, [sp, #320]
    ldp x26, x27, [sp, #336]
    ldp x28, x29, [sp, #352]
    ldr x30, [sp, #368]
    add sp, sp, #544
.global idroid_jscvt_template_resume
idroid_jscvt_template_resume:
    b .  // replaced with a direct branch to original site + 4
.Ljscvt_fallback:
    ldr x0, [sp, #376]
    msr nzcv, x0
    ldr x0, [sp, #384]
    msr fpsr, x0
    ldr x0, [sp, #392]
    msr fpcr, x0
    ldp x0, x1, [sp, #128]
    ldp x2, x3, [sp, #144]
    ldp x4, x5, [sp, #160]
    ldp x6, x7, [sp, #176]
    ldp x8, x9, [sp, #192]
    ldp x10, x11, [sp, #208]
    ldp x12, x13, [sp, #224]
    ldp x14, x15, [sp, #240]
    ldp x16, x17, [sp, #256]
    ldp x18, x19, [sp, #272]
    ldp x20, x21, [sp, #288]
    ldp x22, x23, [sp, #304]
    ldp x24, x25, [sp, #320]
    ldp x26, x27, [sp, #336]
    ldp x28, x29, [sp, #352]
    ldr x30, [sp, #368]
    add sp, sp, #544
.global idroid_jscvt_template_fault
idroid_jscvt_template_fault:
    .inst 0x00000000  // UDF: SIGILL fallback if FPCR cannot be emulated in place
    .balign 8
.global idroid_jscvt_template_site
idroid_jscvt_template_site:
    .quad 0
.global idroid_jscvt_template_insn
idroid_jscvt_template_insn:
    .word 0
.global idroid_jscvt_template_magic
idroid_jscvt_template_magic:
    .word 0x4a534356  // 'JSCV' marker
.global idroid_jscvt_template_origin
idroid_jscvt_template_origin:
    .quad 0
.global idroid_jscvt_template_helper
idroid_jscvt_template_helper:
    .quad 0
.global idroid_jscvt_template_end
idroid_jscvt_template_end:
