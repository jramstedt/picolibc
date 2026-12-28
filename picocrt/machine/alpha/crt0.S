#include <alpha/regdef.h>

    .arch ev56

    .section .preserve, "aw", @nobits
    /* 8 KB aligned SCB page for OpenVMS PALcode (in .bss) */
    .align 13
vms_scb:
    .space 8192
    .align 3
hwrpb_ptr:
    .space 8
pal_flavor:
    .space 8                     /* 1 = OpenVMS, 2 = OSF/1 */
vms_unique:
    .space 8                     /* Emulated PAL_rduniq/wruniq storage for OpenVMS PALcode */

    .section .bss
    .align 3
__alpha_pending_fpe_code:
    .space 8
__alpha_pending_fpe_pc:
    .space 8

    .section .text.init.enter, "ax"
    .global _start
    .global hwrpb_ptr
    .align 4
    .ent _start
_start:
    .frame sp, 0, ra

    /* 1. Establish Global Pointer ($29 / $gp) */
    br      pv, 1f
1:  ldgp    gp, 0(pv)
    .prologue 1

    /* 2. Keep SRM's valid bootstrap stack, 16-byte aligned */
    bic     sp, 15, sp

    /* 3. Store architectural SRM virtual HWRPB (0x10000000) */
    ldah    t0, 0x1000(zero)
    stq     t0, hwrpb_ptr

    /* 4. Detect active PALcode flavor from struct SLOT -> PAL_REV (slot + 0xA8):
     *      PAL_REV byte 2: 1 = OpenVMS PALcode      -> call_pal 0x0c (MTPR_FEN)
     *                      2 = Digital UNIX PALcode -> call_pal 0x2b (PAL_wrfen)
     */
    ldq     t1, 0xA0(t0)        /* Read SLOT_OFFSET (HWRPB + 0xA0) */
    addq    t0, t1, t1          /* t1 = struct SLOT base */
    ldq     t2, 0xA8(t1)        /* Read PAL_REV at slot + 0xA8 */
    extbl   t2, 2, t2           /* Extract byte 2: PALcode type (1 = OpenVMS, 2 = OSF/1) */
    stq     t2, pal_flavor
    cmpeq   t2, 1, t2           /* Is OpenVMS PALcode running? */
    lda     a0, 1(zero)         /* $16 ($a0) = 1 (enable FPU) */
    beq     t2, osf_pal_init

    /* =====================================================================
     * OpenVMS PALcode Initialization (PAL_REV byte 2 == 1)
     * ===================================================================== */
vms_pal_init:
    call_pal 0x0c                 /* EVX$PAL_MTPR_FEN (enable FPU) */

    /* Zero out the 8 KB vms_scb page */
    lda     t0, vms_scb
    lda     t1, 8192(zero)
1:  stq     zero, 0(t0)
    addq    t0, 8, t0
    subq    t1, 8, t1
    bne     t1, 1b

    /* Default all 512 SCB entries (16 bytes each) to halt_trap so any
     * unexpected fault (MMU 0x80-0xC0, Unaligned 0x400, Illegal Op 0x420)
     * cleanly drops back to SRM instead of jumping to address 0. */
    lda     t0, vms_scb
    lda     t1, 8192(zero)
    lda     t2, halt_trap
2:  stq     t2, 0(t0)           /* Handler entry address */
    stq     zero, 8(t0)         /* Handler parameter */
    addq    t0, 16, t0
    subq    t1, 16, t1
    bne     t1, 2b

    /* Install OPDEC handler at SCB + 0x420 to emulate OSF/1 rduniq/wruniq */
    lda     t0, vms_scb
    lda     t1, vms_opdec_handler
    stq     t1, 0x420(t0)       /* Entry address */
    stq     zero, 0x428(t0)     /* Parameter */

    /* Install Arithmetic Trap handler at SCB + 0x500 */
    lda     t0, vms_scb
    lda     t1, vms_arith_handler
    stq     t1, 0x500(t0)       /* Entry address */
    stq     zero, 0x508(t0)     /* Parameter */

    /* Load SCB PFN (phys_addr >> 13) into SCBB via EVX$PAL_MTPR_SCBB (23) */
    lda     t0, vms_scb
    bge     t0, 3f              /* If bit 63 == 0 (SRM VMA), look up PTE via VPTB */

    /* KSEG direct superpage */
    sll     t0, 21, t0          /* Clear upper 21 bits to get 43-bit phys addr */
    srl     t0, 34, a0          /* Shift right by (21 + 13) = 34 -> PFN */
    br      zero, 4f

3:  /* SRM VMA: read L3 PTE directly from self-mapped VPTB (HWRPB + 0x70) */
    ldq     t1, hwrpb_ptr
    ldq     t1, 0x70(t1)        /* t1 = VPTB (typically 0xfffffffe00000000) */
    srl     t0, 13, t2          /* VPN = va >> 13 */
    s8addq  t2, t1, t1          /* t1 = VPTB + VPN * 8 (L3 PTE virtual address) */
    ldq     t1, 0(t1)           /* Read 64-bit L3 PTE */
    srl     t1, 32, a0          /* Extract physical PFN from PTE<63:32> */

4:  call_pal 0x17               /* EVX$PAL_MTPR_SCBB */
    br      zero, fpu_fpcr_init

    /* =====================================================================
     * Digital UNIX / OSF/1 PALcode Initialization (PAL_REV byte 2 == 2)
     * ===================================================================== */
osf_pal_init:
    call_pal 0x2b               /* PAL_wrfen (enable FPU) */

    /* Register entArith handler (vector 1) via PAL_wrent (0x34) */
    lda     a0, osf_arith_handler
    lda     a1, 1(zero)         /* vector 1 = entArith */
    call_pal 0x34               /* PAL_wrent */

    /* Register halt_trap for entMM (2), entIF (3), and entUna (4) */
    lda     a0, halt_trap
    lda     a1, 2(zero)         /* vector 2 = entMM (memory management fault) */
    call_pal 0x34

    lda     a0, halt_trap
    lda     a1, 3(zero)         /* vector 3 = entIF (instruction fault) */
    call_pal 0x34

    lda     a0, halt_trap
    lda     a1, 4(zero)         /* vector 4 = entUna (unaligned access) */
    call_pal 0x34

    /* =====================================================================
     * Common FPCR Initialization (IEEE Round-to-Nearest, traps masked)
     * ===================================================================== */
fpu_fpcr_init:
    /* 4b. Initialize FPCR: IEEE Round-to-Nearest (0x0800000000000000)
     *     Keep hardware trap enables active (disable bits = 0) so /sui
     *     instructions trap into alpha_ieee_complete() for exact IEEE-754 results. */
    lda     sp, -16(sp)
    ldah    t0, 0x0800(zero)
    sll     t0, 32, t0
    stq     t0, 0(sp)
    ldt     $f0, 0(sp)
    mt_fpcr $f0
    lda     sp, 16(sp)

    /* 5. Load _cstart's address into PV ($27), pass HWRPB in $16 ($a0), and call */
    mov     zero, ra
    ldq     a0, hwrpb_ptr
    lda     pv, _cstart
    jsr     ra, (pv), _cstart
    ldgp    gp, 0(ra)

    /* 6. Halt back to SRM >>> prompt */
halt_trap:
    call_pal 0x00
    br      zero, halt_trap
.end _start

/* =========================================================================
 * Arithmetic Trap Handlers (OSF/1 and OpenVMS)
 *
 * OSF/1 Frame (432 bytes allocated by handler):
 *   0..247   (248 bytes): Saved $f0..$f30 ($f31 is hardware zero)
 *   248..255   (8 bytes): Saved FPCR (fpregs[31])
 *   256..407 (152 bytes): Saved volatile integer regs ($0..$8, $19..$28)
 *   432..479  (48 bytes): PALcode frame (432=ps, 440=pc, 448=gp, 456=a0, 464=a1, 472=a2)
 * ========================================================================= */
    .align 4
    .ent osf_arith_handler
osf_arith_handler:
    .frame sp, 432, ra
    .prologue 0
    lda     sp, -432(sp)

    /* Save FPU registers $f0..$f30 and FPCR into fpregs[0..31] */
    stt     $f0,    0(sp)
    stt     $f1,    8(sp)
    stt     $f2,   16(sp)
    stt     $f3,   24(sp)
    stt     $f4,   32(sp)
    stt     $f5,   40(sp)
    stt     $f6,   48(sp)
    stt     $f7,   56(sp)
    stt     $f8,   64(sp)
    stt     $f9,   72(sp)
    stt     $f10,  80(sp)
    stt     $f11,  88(sp)
    stt     $f12,  96(sp)
    stt     $f13, 104(sp)
    stt     $f14, 112(sp)
    stt     $f15, 120(sp)
    stt     $f16, 128(sp)
    stt     $f17, 136(sp)
    stt     $f18, 144(sp)
    stt     $f19, 152(sp)
    stt     $f20, 160(sp)
    stt     $f21, 168(sp)
    stt     $f22, 176(sp)
    stt     $f23, 184(sp)
    stt     $f24, 192(sp)
    stt     $f25, 200(sp)
    stt     $f26, 208(sp)
    stt     $f27, 216(sp)
    stt     $f28, 224(sp)
    stt     $f29, 232(sp)
    stt     $f30, 240(sp)

    mf_fpcr $f0
    stt     $f0,  248(sp)

    /* Save ALL integer registers not saved by OSF/1 PALcode ($0..$8, $19..$28) */
    stq     v0,  256(sp)
    stq     t0,  264(sp)
    stq     t1,  272(sp)
    stq     t2,  280(sp)
    stq     t3,  288(sp)
    stq     t4,  296(sp)
    stq     t5,  304(sp)
    stq     t6,  312(sp)
    stq     t7,  320(sp)
    stq     a3,  328(sp)
    stq     a4,  336(sp)
    stq     a5,  344(sp)
    stq     t8,  352(sp)
    stq     t9,  360(sp)
    stq     t10, 368(sp)
    stq     t11, 376(sp)
    stq     ra,  384(sp)
    stq     pv,  392(sp)
    .set noat
    stq     AT,  400(sp)
    .set at

    /* Establish C $gp and call alpha_ieee_complete(pc, exc_sum, reg_mask, fpregs) */
    br      pv, 1f
1:  ldgp    gp, 0(pv)

    mov     a1, a2              /* a2 = incoming reg_mask ($17) */
    mov     a0, a1              /* a1 = incoming exc_sum ($16) */
    ldq     a0, 440(sp)         /* a0 = OSF/1 saved PC (432 + 8) */
    mov     sp, a3              /* a3 = fpregs[0..31] */
    lda     pv, alpha_ieee_complete
    jsr     ra, (pv), alpha_ieee_complete
    mov     v0, t0              /* Preserve si_code return value across v0 restore */

    /* Restore updated FPCR and FPU registers */
    ldt     $f0,  248(sp)
    mt_fpcr $f0

    ldt     $f0,    0(sp)
    ldt     $f1,    8(sp)
    ldt     $f2,   16(sp)
    ldt     $f3,   24(sp)
    ldt     $f4,   32(sp)
    ldt     $f5,   40(sp)
    ldt     $f6,   48(sp)
    ldt     $f7,   56(sp)
    ldt     $f8,   64(sp)
    ldt     $f9,   72(sp)
    ldt     $f10,  80(sp)
    ldt     $f11,  88(sp)
    ldt     $f12,  96(sp)
    ldt     $f13, 104(sp)
    ldt     $f14, 112(sp)
    ldt     $f15, 120(sp)
    ldt     $f16, 128(sp)
    ldt     $f17, 136(sp)
    ldt     $f18, 144(sp)
    ldt     $f19, 152(sp)
    ldt     $f20, 160(sp)
    ldt     $f21, 168(sp)
    ldt     $f22, 176(sp)
    ldt     $f23, 184(sp)
    ldt     $f24, 192(sp)
    ldt     $f25, 200(sp)
    ldt     $f26, 208(sp)
    ldt     $f27, 216(sp)
    ldt     $f28, 224(sp)
    ldt     $f29, 232(sp)
    ldt     $f30, 240(sp)

  /* If alpha_ieee_complete returned non-zero (unmasked exception),
     * redirect PAL_rti return PC to __alpha_fpe_trampoline so PALcode
     * cleanly exits trap state before raise(SIGFPE) / siglongjmp runs. */
    beq     t0, 2f
    stq     t0, __alpha_pending_fpe_code
    ldq     t1, 440(sp)         /* Original fault_pc in OSF/1 PAL frame */
    stq     t1, __alpha_pending_fpe_pc
    lda     t1, __alpha_fpe_trampoline
    stq     t1, 440(sp)         /* Overwrite return PC for PAL_rti */
2:

    /* Restore all saved integer registers */
    ldq     v0,  256(sp)
    ldq     t0,  264(sp)
    ldq     t1,  272(sp)
    ldq     t2,  280(sp)
    ldq     t3,  288(sp)
    ldq     t4,  296(sp)
    ldq     t5,  304(sp)
    ldq     t6,  312(sp)
    ldq     t7,  320(sp)
    ldq     a3,  328(sp)
    ldq     a4,  336(sp)
    ldq     a5,  344(sp)
    ldq     t8,  352(sp)
    ldq     t9,  360(sp)
    ldq     t10, 368(sp)
    ldq     t11, 376(sp)
    ldq     ra,  384(sp)
    ldq     pv,  392(sp)
    .set noat
    ldq     AT,  400(sp)
    .set at

    lda     sp, 432(sp)
    call_pal 0x3f               /* OSF/1 PAL_rti */

osf_fpe_deliver:
    mov     t0, a0              /* a0 = si_code (FPE_FLT*) */
    ldq     a1, 440(sp)         /* a1 = fault_pc */
    lda     sp, 480(sp)         /* Unwind handler (432) + PAL frame (48) */
    lda     pv, __alpha_fpe_trap
    jsr     ra, (pv), __alpha_fpe_trap
    br      zero, halt_trap
.end osf_arith_handler

/* =========================================================================
 * OpenVMS Frame (400 bytes allocated by handler):
 *   0..247   (248 bytes): Saved $f0..$f30
 *   248..255   (8 bytes): Saved FPCR (fpregs[31])
 *   256..391 (136 bytes): Saved integer regs not in VMS frame ($0,$1,$8,$16..$29)
 *   400..447  (48 bytes): VMS frame (400=r2, 408=r3, 416=r4, 424=r5, 432=pc, 440=ps)
 * ========================================================================= */
    .align 4
    .ent vms_arith_handler
vms_arith_handler:
    .frame sp, 400, ra
    .prologue 0
    lda     sp, -400(sp)

    /* Save FPU registers $f0..$f30 and FPCR into fpregs[0..31] */
    stt     $f0,    0(sp)
    stt     $f1,    8(sp)
    stt     $f2,   16(sp)
    stt     $f3,   24(sp)
    stt     $f4,   32(sp)
    stt     $f5,   40(sp)
    stt     $f6,   48(sp)
    stt     $f7,   56(sp)
    stt     $f8,   64(sp)
    stt     $f9,   72(sp)
    stt     $f10,  80(sp)
    stt     $f11,  88(sp)
    stt     $f12,  96(sp)
    stt     $f13, 104(sp)
    stt     $f14, 112(sp)
    stt     $f15, 120(sp)
    stt     $f16, 128(sp)
    stt     $f17, 136(sp)
    stt     $f18, 144(sp)
    stt     $f19, 152(sp)
    stt     $f20, 160(sp)
    stt     $f21, 168(sp)
    stt     $f22, 176(sp)
    stt     $f23, 184(sp)
    stt     $f24, 192(sp)
    stt     $f25, 200(sp)
    stt     $f26, 208(sp)
    stt     $f27, 216(sp)
    stt     $f28, 224(sp)
    stt     $f29, 232(sp)
    stt     $f30, 240(sp)

    mf_fpcr $f0
    stt     $f0,  248(sp)

    /* Save all caller-saved integer registers not in VMS trap frame */
    stq     v0,  256(sp)
    stq     t0,  264(sp)
    stq     t7,  272(sp)
    stq     t8,  280(sp)
    stq     t9,  288(sp)
    stq     t10, 296(sp)
    stq     t11, 304(sp)
    stq     ra,  312(sp)
    stq     pv,  320(sp)
    .set noat
    stq     AT,  328(sp)
    .set at
    stq     gp,  336(sp)
    stq     a0,  344(sp)
    stq     a1,  352(sp)
    stq     a2,  360(sp)
    stq     a3,  368(sp)
    stq     a4,  376(sp)
    stq     a5,  384(sp)

    /* Establish C $gp and call alpha_ieee_complete(pc, exc_sum, reg_mask, fpregs) */
    br      pv, 1f
1:  ldgp    gp, 0(pv)

    ldq     a0, 432(sp)         /* OpenVMS saved PC (400 + 32) */
    ldq     a1, 416(sp)         /* OpenVMS saved r4 = exc_sum (400 + 16) */
    ldq     a2, 424(sp)         /* OpenVMS saved r5 = reg_mask (400 + 24) */
    mov     sp, a3              /* fpregs[0..31] */
    lda     pv, alpha_ieee_complete
    jsr     ra, (pv), alpha_ieee_complete
    mov     v0, t0              /* Preserve si_code return value */

    /* Restore updated FPCR and FPU registers */
    ldt     $f0,  248(sp)
    mt_fpcr $f0

    ldt     $f0,    0(sp)
    ldt     $f1,    8(sp)
    ldt     $f2,   16(sp)
    ldt     $f3,   24(sp)
    ldt     $f4,   32(sp)
    ldt     $f5,   40(sp)
    ldt     $f6,   48(sp)
    ldt     $f7,   56(sp)
    ldt     $f8,   64(sp)
    ldt     $f9,   72(sp)
    ldt     $f10,  80(sp)
    ldt     $f11,  88(sp)
    ldt     $f12,  96(sp)
    ldt     $f13, 104(sp)
    ldt     $f14, 112(sp)
    ldt     $f15, 120(sp)
    ldt     $f16, 128(sp)
    ldt     $f17, 136(sp)
    ldt     $f18, 144(sp)
    ldt     $f19, 152(sp)
    ldt     $f20, 160(sp)
    ldt     $f21, 168(sp)
    ldt     $f22, 176(sp)
    ldt     $f23, 184(sp)
    ldt     $f24, 192(sp)
    ldt     $f25, 200(sp)
    ldt     $f26, 208(sp)
    ldt     $f27, 216(sp)
    ldt     $f28, 224(sp)
    ldt     $f29, 232(sp)
    ldt     $f30, 240(sp)

  /* If alpha_ieee_complete returned non-zero (unmasked exception),
     * redirect PAL_rti return PC to __alpha_fpe_trampoline so PALcode
     * cleanly exits trap state before raise(SIGFPE) / siglongjmp runs. */
    beq     t0, 2f
    stq     t0, __alpha_pending_fpe_code
    ldq     t1, 432(sp)         /* Original fault_pc in OpenVMS PAL frame */
    stq     t1, __alpha_pending_fpe_pc
    lda     t1, __alpha_fpe_trampoline
    stq     t1, 432(sp)         /* Overwrite return PC for EVX$PAL_REI */
2:

    /* Restore integer registers */
    ldq     v0,  256(sp)
    ldq     t0,  264(sp)
    ldq     t7,  272(sp)
    ldq     t8,  280(sp)
    ldq     t9,  288(sp)
    ldq     t10, 296(sp)
    ldq     t11, 304(sp)
    ldq     ra,  312(sp)
    ldq     pv,  320(sp)
    .set noat
    ldq     AT,  328(sp)
    .set at
    ldq     gp,  336(sp)
    ldq     a0,  344(sp)
    ldq     a1,  352(sp)
    ldq     a2,  360(sp)
    ldq     a3,  368(sp)
    ldq     a4,  376(sp)
    ldq     a5,  384(sp)

    lda     sp, 400(sp)
    call_pal 0x92               /* OpenVMS EVX$PAL_REI */

vms_fpe_deliver:
    mov     t0, a0              /* a0 = si_code (FPE_FLT*) */
    ldq     a1, 432(sp)         /* a1 = fault_pc */
    lda     sp, 448(sp)         /* Unwind handler (400) + PAL frame (48) */
    lda     pv, __alpha_fpe_trap
    jsr     ra, (pv), __alpha_fpe_trap
    br      zero, halt_trap
.end vms_arith_handler

/* =========================================================================
 * OpenVMS OPDEC handler
 * ========================================================================= */
    .align 4
    .ent vms_opdec_handler
vms_opdec_handler:
    .frame sp, 32, ra
    .prologue 0
    lda     sp, -32(sp)
    stq     t0, 0(sp)
    stq     t1, 8(sp)
    stq     gp, 16(sp)

    br      t0, 1f
1:  ldgp    gp, 0(t0)

    /* OpenVMS SCB frame at 32(sp):
     * 32=r2, 40=r3, 48=r4, 56=r5, 64=pc (points to faulting instruction), 72=ps */
    ldq     t0, 64(sp)          /* Faulting PC */
    ldl     t1, 0(t0)           /* Faulting 32-bit instruction */

    /* Check for call_pal 0x9e (0x0000009e = rduniq) */
    cmpeq   t1, 0x9e, t1
    beq     t1, 2f
    ldq     v0, vms_unique
    addq    t0, 4, t0
    stq     t0, 64(sp)          /* Advance PC past call_pal */
    br      zero, 3f

2:  /* Check for call_pal 0x9f (0x0000009f = wruniq) */
    ldl     t1, 0(t0)
    cmpeq   t1, 0x9f, t1
    beq     t1, 4f
    stq     a0, vms_unique
    addq    t0, 4, t0
    stq     t0, 64(sp)          /* Advance PC past call_pal */

3:  ldq     t0, 0(sp)
    ldq     t1, 8(sp)
    ldq     gp, 16(sp)
    lda     sp, 32(sp)
    call_pal 0x92               /* EVX$PAL_REI */

4:  br      zero, halt_trap
.end vms_opdec_handler


/* =========================================================================
 * Normal-Context FPE Trampoline (Entered via PAL_rti / EVX$PAL_REI)
 *
 * Calls __alpha_fpe_trap(si_code, fault_pc), which invokes raise(SIGFPE).
 * If the signal handler calls siglongjmp(), control transfers cleanly in
 * normal mode. If the signal handler returns, registers are restored and
 * execution resumes at fault_pc.
 * ========================================================================= */
    .align 4
    .ent __alpha_fpe_trampoline
__alpha_fpe_trampoline:
    .frame sp, 224, ra
    .prologue 0
    lda     sp, -224(sp)

    /* Save all volatile integer & FP registers in case signal handler returns */
    stq     v0,    0(sp)
    stq     t0,    8(sp)
    stq     t1,   16(sp)
    stq     t2,   24(sp)
    stq     t3,   32(sp)
    stq     t4,   40(sp)
    stq     t5,   48(sp)
    stq     t6,   56(sp)
    stq     t7,   64(sp)
    stq     a0,   72(sp)
    stq     a1,   80(sp)
    stq     a2,   88(sp)
    stq     a3,   96(sp)
    stq     a4,  104(sp)
    stq     a5,  112(sp)
    stq     t8,  120(sp)
    stq     t9,  128(sp)
    stq     t10, 136(sp)
    stq     t11, 144(sp)
    stq     ra,  152(sp)
    stq     pv,  160(sp)
    stq     gp,  168(sp)
    .set noat
    stq     AT,  176(sp)
    .set at

    /* Establish C $gp */
    br      pv, 1f
1:  ldgp    gp, 0(pv)

    ldq     a0, __alpha_pending_fpe_code
    ldq     a1, __alpha_pending_fpe_pc
    stq     a1, 184(sp)         /* Save fault_pc on stack for return */

    lda     pv, __alpha_fpe_trap
    jsr     ra, (pv), __alpha_fpe_trap

    /* If raise(SIGFPE) returned normally (e.g., SIG_IGN), resume at fault_pc */
    ldq     t0, 184(sp)
    stq     t0, 192(sp)         /* Stash resume PC */

    ldq     v0,    0(sp)
    ldq     t0,    8(sp)
    ldq     t1,   16(sp)
    ldq     t2,   24(sp)
    ldq     t3,   32(sp)
    ldq     t4,   40(sp)
    ldq     t5,   48(sp)
    ldq     t6,   56(sp)
    ldq     t7,   64(sp)
    ldq     a0,   72(sp)
    ldq     a1,   80(sp)
    ldq     a2,   88(sp)
    ldq     a3,   96(sp)
    ldq     a4,  104(sp)
    ldq     a5,  112(sp)
    ldq     t8,  120(sp)
    ldq     t9,  128(sp)
    ldq     t10, 136(sp)
    ldq     t11, 144(sp)
    ldq     ra,  152(sp)
    ldq     pv,  160(sp)
    ldq     gp,  168(sp)
    .set noat
    ldq     AT,  176(sp)
    .set at

    /* Load resume PC into $28 (AT) after restoring stack */
    .set noat
    ldq     AT,  192(sp)
    .set at
    lda     sp, 224(sp)
    .set noat
    jmp     zero, (AT)
    .set at
.end __alpha_fpe_trampoline