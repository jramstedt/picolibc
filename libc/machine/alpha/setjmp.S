#include <alpha/regdef.h>

.global setjmp
.align 4
.ent setjmp
setjmp:
    .frame sp, 0, ra
    .prologue 0

    /* Tries to fill quad issue pipeline, */
    /* but all stores issue trough E0 */

    stq     s0, 0(a0)
    stq     s1, 8(a0)
    stq     s2, 16(a0)
    stq     s3, 24(a0) /**/
    stq     s4, 32(a0)
    stq     s5, 40(a0)
    stq     s6, 48(a0)
    stq     gp, 56(a0) /**/
    stq     sp, 64(a0)
    stq     ra, 72(a0)

    stt     $f2, 80(a0)
    stt     $f3, 88(a0) /**/
    stt     $f4, 96(a0)
    stt     $f5, 104(a0)
    stt     $f6, 112(a0)
    stt     $f7, 120(a0) /**/

    /* Parallel issues stt to E0 and mov/ret to E1 */

    stt     $f8, 128(a0)
    mov     zero, v0
    stt     $f9, 136(a0)
    ret     zero, (ra), 1
.end setjmp

.global longjmp
.align 4
.ent longjmp
longjmp:
    .frame sp, 0, ra
    .prologue 0

    /* Loads ra early to avoid stall (in ret) if L1 is missed */

    ldq     ra, 72(a0)
    ldq     s0, 0(a0)
    ldq     s1, 8(a0)
    ldq     s2, 16(a0) /**/
    ldq     s3, 24(a0)
    ldq     s4, 32(a0)
    ldq     s5, 40(a0)
    ldq     s6, 48(a0) /**/
    ldq     gp, 56(a0)
    ldq     sp, 64(a0)

    ldt     $f2, 80(a0)
    ldt     $f3, 88(a0) /**/
    ldt     $f4, 96(a0)
    ldt     $f5, 104(a0)
    ldt     $f6, 112(a0)
    ldt     $f7, 120(a0) /**/

    /* parallel issue E0 and E1 */
    ldt     $f8, 128(a0)
    mov     a1, v0
    ldt     $f9, 136(a0)
    cmoveq  a1, 1, v0 /**/

    ret     zero, (ra), 1
.end longjmp
