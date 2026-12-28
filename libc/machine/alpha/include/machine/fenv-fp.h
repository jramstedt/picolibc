/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Alpha Hardware FPCR Inline Operations
 */

#ifndef _MACHINE_FENV_FP_H_
#define _MACHINE_FENV_FP_H_

/* Forward prototypes for -Wmissing-prototypes when __declare_fenv_inline is non-static */
int feclearexcept(int __excepts) __picolibc_export;
int fegetexceptflag(fexcept_t *__flagp, int __excepts) __picolibc_export;
int feraiseexcept(int __excepts) __picolibc_export;
int fesetexceptflag(const fexcept_t *__flagp, int __excepts) __picolibc_export;
int fetestexcept(int __excepts) __picolibc_export;
#if __ISO_C_VISIBLE >= 2023 || __GNU_VISIBLE
int fesetexcept(int __excepts) __picolibc_export;
#endif
int fegetround(void) __picolibc_export;
int fesetround(int __round) __picolibc_export;
int fegetenv(fenv_t *__envp) __picolibc_export;
int feholdexcept(fenv_t *__envp) __picolibc_export;
int fesetenv(const fenv_t *__envp) __picolibc_export;
int feupdateenv(const fenv_t *__envp) __picolibc_export;

#if __GNU_VISIBLE
extern int __alpha_fe_enabled;
#endif

#define __alpha_get_fpcr(fpcr_var) \
    __asm__ __volatile__("excb; mf_fpcr %0; excb" : "=f"(fpcr_var))

#define __alpha_set_fpcr(fpcr_val) do { \
    uint64_t __v = (fpcr_val); \
    if (__v & _FPCR_ALL_STAT_MASK) \
        __v |= _FPCR_SUM_BIT; \
    else \
        __v &= ~_FPCR_SUM_BIT; \
    __asm__ __volatile__("excb; mt_fpcr %0; excb" : : "f"(__v)); \
} while (0)

__declare_fenv_inline(int)
feclearexcept(int excepts)
{
    uint64_t mask = ((uint64_t)(excepts & FE_ALL_EXCEPT)) << _FPCR_EXC_SHIFT;
    uint64_t fpcr;
    __alpha_get_fpcr(fpcr);
    fpcr &= ~mask;
    __alpha_set_fpcr(fpcr);
    return 0;
}

__declare_fenv_inline(int)
fegetexceptflag(fexcept_t *flagp, int excepts)
{
    uint64_t fpcr;
    __alpha_get_fpcr(fpcr);
    *flagp = (fexcept_t)((fpcr >> _FPCR_EXC_SHIFT) & (uint64_t)(excepts & FE_ALL_EXCEPT));
    return 0;
}

extern void __alpha_fpe_trap(int __si_code, uint64_t __fault_pc);

__declare_fenv_inline(int)
feraiseexcept(int excepts)
{
    int masked = excepts & FE_ALL_EXCEPT;
    uint64_t mask = ((uint64_t)masked) << _FPCR_EXC_SHIFT;
    uint64_t fpcr;
    __alpha_get_fpcr(fpcr);
    fpcr |= mask;
    __alpha_set_fpcr(fpcr);

#if __GNU_VISIBLE
    int trapped = masked & __alpha_fe_enabled;
    if (trapped) {
        int code = (trapped & FE_INVALID)   ? 7 : /* FPE_FLTINV */
                   (trapped & FE_DIVBYZERO) ? 3 : /* FPE_FLTDIV */
                   (trapped & FE_OVERFLOW)  ? 4 : /* FPE_FLTOVF */
                   (trapped & FE_UNDERFLOW) ? 5 : /* FPE_FLTUND */
                                              6;  /* FPE_FLTRES */
        __alpha_fpe_trap(code, 0);
    }
#endif
    return 0;
}

#if __ISO_C_VISIBLE >= 2023 || __GNU_VISIBLE
__declare_fenv_inline(int)
fesetexcept(int excepts)
{
    return feraiseexcept(excepts);
}
#endif

__declare_fenv_inline(int)
fesetexceptflag(const fexcept_t *flagp, int excepts)
{
    uint64_t mask = ((uint64_t)(excepts & FE_ALL_EXCEPT)) << _FPCR_EXC_SHIFT;
    uint64_t vals = ((uint64_t)(*flagp & (fexcept_t)excepts & FE_ALL_EXCEPT)) << _FPCR_EXC_SHIFT;
    uint64_t fpcr;
    __alpha_get_fpcr(fpcr);
    fpcr = (fpcr & ~mask) | vals;
    __alpha_set_fpcr(fpcr);
    return 0;
}

__declare_fenv_inline(int)
fetestexcept(int excepts)
{
    uint64_t fpcr;
    __alpha_get_fpcr(fpcr);
    return (int)((fpcr >> _FPCR_EXC_SHIFT) & (uint64_t)(excepts & FE_ALL_EXCEPT));
}

__declare_fenv_inline(int)
fegetround(void)
{
    uint64_t fpcr;
    __alpha_get_fpcr(fpcr);
    return (int)((fpcr & _FPCR_RMODE_MASK) >> _FPCR_RMODE_SHIFT);
}

__declare_fenv_inline(int)
fesetround(int round)
{
    if ((unsigned int)round > 3U) {
        return -1;
    }
    uint64_t fpcr;
    __alpha_get_fpcr(fpcr);
    fpcr = (fpcr & ~_FPCR_RMODE_MASK) | ((uint64_t)round << _FPCR_RMODE_SHIFT);
    __alpha_set_fpcr(fpcr);
    return 0;
}

__declare_fenv_inline(int)
fegetenv(fenv_t *envp)
{
    __alpha_get_fpcr(*envp);
    return 0;
}

__declare_fenv_inline(int)
feholdexcept(fenv_t *envp)
{
    uint64_t fpcr;
    __alpha_get_fpcr(fpcr);
    *envp = fpcr;
    fpcr &= ~_FPCR_EXC_MASK;
    __alpha_set_fpcr(fpcr);
    return 0;
}

__declare_fenv_inline(int)
fesetenv(const fenv_t *envp)
{
    __alpha_set_fpcr(*envp);
    return 0;
}

__declare_fenv_inline(int)
feupdateenv(const fenv_t *envp)
{
    uint64_t fpcr;
    __alpha_get_fpcr(fpcr);
    uint64_t old_exc = fpcr & _FPCR_EXC_MASK;
    __alpha_set_fpcr(*envp | old_exc);
    return 0;
}

#if __GNU_VISIBLE
int feenableexcept(int __excepts) __picolibc_export;
int fedisableexcept(int __excepts) __picolibc_export;
int fegetexcept(void) __picolibc_export;

__declare_fenv_inline(int)
fegetexcept(void)
{
    return __alpha_fe_enabled & FE_ALL_EXCEPT;
}

__declare_fenv_inline(int)
feenableexcept(int excepts)
{
    int old = __alpha_fe_enabled & FE_ALL_EXCEPT;
    __alpha_fe_enabled |= (excepts & FE_ALL_EXCEPT);
    return old;
}

__declare_fenv_inline(int)
fedisableexcept(int excepts)
{
    int old = __alpha_fe_enabled & FE_ALL_EXCEPT;
    __alpha_fe_enabled &= ~(excepts & FE_ALL_EXCEPT);
    return old;
}
#endif /* __GNU_VISIBLE */

#endif /* _MACHINE_FENV_FP_H_ */
