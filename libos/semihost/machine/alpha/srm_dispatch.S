#include <alpha/regdef.h>

.global srm_callback_dispatch
.align 4
.ent srm_callback_dispatch
srm_callback_dispatch:
    .frame  sp, 16, ra
    ldgp    gp, 0(pv)
    lda     sp, -16(sp)
    stq     ra, 0(sp)
    stq     gp, 8(sp)
    .prologue 1

    /*
     * Incoming ABI arguments:
     * a0 ($16) = SRM console command (1 = GETC, 2 = PUTS)
     * a1 ($17) = Console unit (0)
     * a2 ($18) = Buffer virtual address (PUTS) or 0 (GETC)
     * a3 ($19) = Byte length (PUTS) or 0 (GETC)
     */

    /* Load HWRPB -> CRB (HWRPB + *(HWRPB + 0xC0)) */
    ldq     t0, hwrpb_ptr
    ldq     t1, 0xC0(t0)
    addq    t0, t1, t2

    /* Load OpenVMS DISPATCH procedure descriptor ($27) and entry address ($3) */
    ldq     pv, 0(t2)           /* $27 ($pv) = crb->q_VDISPATCH */
    ldq     t2, 8(pv)           /* t2 = PDSC$Q_ENTRY (offset 0x08) */

    /* OpenVMS calling standard: $25 ($ai) = argument count (4) */
    lda     $25, 4(zero)

    /* Invoke SRM firmware */
    jsr     ra, (t2), 0

    /* Restore C $gp and return address */
    ldq     gp, 8(sp)
    ldq     ra, 0(sp)
    lda     sp, 16(sp)
    ret     zero, (ra), 1
.end srm_callback_dispatch
