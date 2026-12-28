/*
* SPDX-License-Identifier: BSD-3-Clause
 *
 * Alpha Hardware Floating-Point Environment (<machine/fenv.h>)
 */

#ifndef _MACHINE_FENV_H_
#define _MACHINE_FENV_H_

#include <stdint.h>

_BEGIN_STD_C

/* C99 exception macros (32-bit int values shifted to FPCR<56:52>) */
#define FE_INVALID      0x01
#define FE_DIVBYZERO    0x02
#define FE_OVERFLOW     0x04
#define FE_UNDERFLOW    0x08
#ifdef _IEEE_FP_INEXACT
#define FE_INEXACT      0x10
#define FE_ALL_EXCEPT \
    (FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW | FE_INEXACT)
#else
#define FE_ALL_EXCEPT \
    (FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW)
#endif

/* C99 rounding direction macros (32-bit int values matching FPCR<59:58> DYN) */
#ifdef _FP_ROUNDING_MODE_D
#define FE_TOWARDZERO   0
#define FE_DOWNWARD     1
#define FE_TONEAREST    2
#define FE_UPWARD       3
#else
#define FE_TONEAREST    2
#endif

/* Alpha FPCR bit layout constants */
#define _FPCR_EXC_SHIFT     52
#define _FPCR_EXC_MASK      (0x1FULL << _FPCR_EXC_SHIFT)
#define _FPCR_ALL_STAT_MASK (0x3FULL << _FPCR_EXC_SHIFT)
#define _FPCR_RMODE_SHIFT   58
#define _FPCR_RMODE_MASK    (0x3ULL << _FPCR_RMODE_SHIFT)
#define _FPCR_SUM_BIT       (1ULL << 63)

typedef uint64_t fenv_t;
typedef uint32_t fexcept_t;

_END_STD_C

#if !defined(__declare_fenv_inline) && defined(__declare_extern_inline)
#define __declare_fenv_inline(type) __declare_extern_inline(type)
#endif

#ifdef __declare_fenv_inline
#include <machine/fenv-fp.h>
#endif

#endif /* _MACHINE_FENV_H_ */
