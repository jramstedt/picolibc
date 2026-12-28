/*
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Pure-Integer IEEE-754 Floating-Point Software Completion Handler for Alpha
 * (Zero FPU instructions emitted; safe inside entArith trap context)
 */

#include <stdint.h>
#include <stddef.h>

/* Tracks user-enabled exceptions set via feenableexcept() / fedisableexcept().
 * Defined weak here in case libm/fenv also provides a definition. */
__attribute__((weak)) int __alpha_fe_enabled = 0;

/* POSIX SIGFPE si_code values (standard values if <signal.h> is unavailable in kernel/PAL) */
#ifndef FPE_INTOVF
#define FPE_INTOVF      2   /* Integer overflow (CVTQL / CVTTQ) */
#define FPE_FLTDIV      3   /* Floating-point divide by zero */
#define FPE_FLTOVF      4   /* Floating-point overflow */
#define FPE_FLTUND      5   /* Floating-point underflow */
#define FPE_FLTRES      6   /* Floating-point inexact result */
#define FPE_FLTINV      7   /* Floating-point invalid operation */
#endif

/* Alpha FPCR bit definitions */
#define FPCR_SUM        (1ULL << 63)
#define FPCR_INED       (1ULL << 62)
#define FPCR_UNFD       (1ULL << 61)
#define FPCR_UNDZ       (1ULL << 60)
#define FPCR_DYN_SHIFT  58
#define FPCR_DYN_MASK   (3ULL << FPCR_DYN_SHIFT)
#define FPCR_IOV        (1ULL << 57)
#define FPCR_INE        (1ULL << 56)
#define FPCR_UNF        (1ULL << 55)
#define FPCR_OVF        (1ULL << 54)
#define FPCR_DZE        (1ULL << 53)
#define FPCR_INV        (1ULL << 52)
#define FPCR_OVFD       (1ULL << 51)
#define FPCR_DZED       (1ULL << 50)
#define FPCR_INVD       (1ULL << 49)
#define FPCR_DNZ        (1ULL << 48)
#define FPCR_DNOD       (1ULL << 47)

/* Rounding modes in FPCR<59:58> */
#define RM_CHOPPED      0ULL    /* Toward zero */
#define RM_MINUS_INF    1ULL    /* Toward -infinity */
#define RM_NEAREST      2ULL    /* Round to nearest even */
#define RM_PLUS_INF     3ULL    /* Toward +infinity */

/* Alpha Opcodes */
#define OP_ITFP         0x14
#define OP_FLTI         0x16
#define OP_FLTL         0x17
#define OP_MISC         0x18
#define OP_JMP          0x1A    /* JMP, JSR, RET, JSR_COROUTINE */
#define OP_BR           0x30
#define OP_BSR          0x34
#define MISC_TRAPB      0x0000

/* Instruction Trap Modifier bits inside fn (bits 10:8 of function field) */
#define FUNC_TRAP_MASK  0x700
#define FUNC_TRAP_SWC   0x400   /* /s software completion qualifier */

/* Base operation codes: fn & 0x03F (bits 10:5 of instruction) */
#define FLTI_FUNC_MASK  0x03F
#define FUNC_ADDS       0x00    /*   0 */
#define FUNC_SUBS       0x01    /*   1 */
#define FUNC_MULS       0x02    /*   2 */
#define FUNC_DIVS       0x03    /*   3 */
#define FUNC_CMPSUN     0x04    /*   4 */
#define FUNC_CMPSEQ     0x05    /*   5 */
#define FUNC_CMPSLT     0x06    /*   6 */
#define FUNC_CMPSLE     0x07    /*   7 */
#define FUNC_CVTST      0x0E    /*  14: Single -> Double */
#define FUNC_CVTSQ      0x0F    /*  15: Single -> Int64 */
#define FUNC_ADDT       0x20    /*  32 */
#define FUNC_SUBT       0x21    /*  33 */
#define FUNC_MULT       0x22    /*  34 */
#define FUNC_DIVT       0x23    /*  35 */
#define FUNC_CMPTUN     0x24    /*  36 */
#define FUNC_CMPTEQ     0x25    /*  37 */
#define FUNC_CMPTLT     0x26    /*  38 */
#define FUNC_CMPTLE     0x27    /*  39 */
#define FUNC_CVTTS      0x2C    /*  44: Double -> Single */
#define FUNC_CVTTQ      0x2F    /*  47: Double -> Int64 */
#define FUNC_CVTQS      0x3C    /*  60: Int64 -> Single */
#define FUNC_CVTQT      0x3E    /*  62: Int64 -> Double */

#define FUNC_SQRTS      0x0B
#define FUNC_SQRTT      0x2B

#define FUNC_CPYS       0x020
#define FUNC_CPYSN      0x021
#define FUNC_CPYSE      0x022
#define FUNC_CVTQL      0x030

#define FUNC_CVTST_S_MASK   0x63F
#define FUNC_CVTST_S        0x62C   /* Single -> Double (/s software completion) */

/* Unpacked IEEE-754 representation (mantissa normalized with implicit bit at bit 62) */
typedef struct {
    int      cls;   /* CLS_ZERO, CLS_FINITE, CLS_INF, CLS_QNAN, CLS_SNAN */
    uint32_t sign;  /* 0 or 1 */
    int32_t  exp;   /* unbiased exponent */
    uint64_t mant;  /* 63-bit significand: bit 62 is integer '1', bits 61:0 are fraction */
} fp_unpacked_t;

enum {
    CLS_ZERO   = 0,
    CLS_FINITE = 1,
    CLS_INF    = 2,
    CLS_QNAN   = 3,
    CLS_SNAN   = 4
};

static inline int is_nan(int cls)
{
    return cls == CLS_QNAN || cls == CLS_SNAN;
}

static inline int is_branch_opcode(uint32_t op)
{
    /* 0x1A = JMP/JSR/RET; 0x30..0x3F = BR, BSR, FBEQ..FBGT, BLBC..BGT */
    return (op == OP_JMP) || (op >= OP_BR && op <= 0x3F);
}

static int clz64(uint64_t x)
{
    if (x == 0) return 64;
    int n = 0;
    if ((x & 0xFFFFFFFF00000000ULL) == 0) { n += 32; x <<= 32; }
    if ((x & 0xFFFF000000000000ULL) == 0) { n += 16; x <<= 16; }
    if ((x & 0xFF00000000000000ULL) == 0) { n += 8;  x <<= 8;  }
    if ((x & 0xF000000000000000ULL) == 0) { n += 4;  x <<= 4;  }
    if ((x & 0xC000000000000000ULL) == 0) { n += 2;  x <<= 2;  }
    if ((x & 0x8000000000000000ULL) == 0) { n += 1; }
    return n;
}

static fp_unpacked_t unpack_t_reg(uint64_t reg, uint64_t fpcr)
{
    fp_unpacked_t r;
    r.sign = (uint32_t)((reg >> 63) & 1ULL);
    int32_t raw_exp = (int32_t)((reg >> 52) & 0x7FFULL);
    uint64_t frac = reg & 0x000FFFFFFFFFFFFFULL;

    if (raw_exp == 0) {
        if (frac == 0 || (fpcr & FPCR_DNZ)) {
            r.cls = CLS_ZERO;
            r.exp = 0;
            r.mant = 0;
        } else {
            int shift = clz64(frac) - 1;
            r.cls = CLS_FINITE;
            r.exp = -1022 - (shift - 10);
            r.mant = frac << shift;
        }
    } else if (raw_exp == 0x7FF) {
        if (frac == 0) {
            r.cls = CLS_INF;
        } else {
            /* Bit 51 of the 52-bit fraction is the Quiet NaN bit */
            r.cls = (frac & (1ULL << 51)) ? CLS_QNAN : CLS_SNAN;
        }
        r.exp = 0;
        r.mant = frac << 10;
    } else {
        r.cls = CLS_FINITE;
        r.exp = raw_exp - 1023;
        r.mant = (1ULL << 62) | (frac << 10);
    }
    return r;
}

static fp_unpacked_t unpack_s_reg(uint64_t reg, uint64_t fpcr)
{
    /* Mask low 29 fraction bits to enforce single-precision operand hygiene */
    uint64_t masked_reg = reg & 0xFFFFFFFFE0000000ULL;
    uint32_t sign = (uint32_t)((masked_reg >> 63) & 1ULL);
    int32_t  raw_exp = (int32_t)((masked_reg >> 52) & 0x7FFULL);
    uint64_t frac = masked_reg & 0x000FFFFFFFFFFFFFULL;

    if (raw_exp == 0) {
        fp_unpacked_t r = { CLS_ZERO, sign, 0, 0 };
        if (frac == 0 || (fpcr & FPCR_DNZ)) {
            return r;
        }
        int shift = clz64(frac) - 1;
        r.cls = CLS_FINITE;
        r.exp = -126 - (shift - 10);
        r.mant = frac << shift;
        return r;
    }
    return unpack_t_reg(masked_reg, fpcr);
}

static inline fp_unpacked_t propagate_nan(fp_unpacked_t a, fp_unpacked_t b, uint64_t *flags)
{
    if (a.cls == CLS_SNAN || b.cls == CLS_SNAN) {
        *flags |= FPCR_INV;
    }
    fp_unpacked_t res = (a.cls == CLS_SNAN) ? a :
                        (b.cls == CLS_SNAN) ? b :
                        is_nan(a.cls)       ? a : b;
    res.cls = CLS_QNAN;
    res.mant |= (1ULL << 61); /* Ensure quiet bit is set */
    return res;
}

static int should_round_up(uint32_t sign, uint64_t rm, uint64_t lsb, uint64_t guard, uint64_t sticky)
{
    if (!guard && !sticky) return 0;
    switch (rm) {
    case RM_NEAREST:
        return guard && (sticky || lsb);
    case RM_PLUS_INF:
        return sign == 0;
    case RM_MINUS_INF:
        return sign != 0;
    case RM_CHOPPED:
    default:
        return 0;
    }
}

static uint64_t pack_fp(fp_unpacked_t v, int is_single, uint64_t rm, uint64_t fpcr, uint64_t *flags)
{
    int32_t min_exp   = is_single ? -126 : -1022;
    int32_t max_exp   = is_single ? 127  : 1023;
    int     frac_bits = is_single ? 23  : 52;
    int     drop_bits = 62 - frac_bits; /* 39 for single, 10 for double */

    if (is_nan(v.cls)) {
        if (v.cls == CLS_SNAN) {
            *flags |= FPCR_INV;
        }
        /* Canonical quiet NaN preserving payload */
        uint64_t qnan_bit = 1ULL << (frac_bits - 1);
        uint64_t payload = (v.mant >> drop_bits) | qnan_bit;
        payload &= (1ULL << frac_bits) - 1;
        return ((uint64_t)v.sign << 63) | (0x7FFULL << 52) | (payload << (52 - frac_bits));
    }
    if (v.cls == CLS_INF) {
        return ((uint64_t)v.sign << 63) | (0x7FFULL << 52);
    }
    if (v.cls == CLS_ZERO || v.mant == 0) {
        return ((uint64_t)v.sign << 63);
    }

    /* Normalize so bit 62 is 1 */
    int lz = clz64(v.mant);
    if (lz > 1) {
        v.mant <<= (lz - 1);
        v.exp  -= (lz - 1);
    } else if (lz == 0) {
        uint64_t sticky = v.mant & 1ULL;
        v.mant = (v.mant >> 1) | sticky;
        v.exp += 1;
    }

    /* Subnormal / Underflow handling */
    if (v.exp < min_exp) {
        /* FPCR_UNDZ: Flush underflowed results directly to signed zero */
        if (fpcr & FPCR_UNDZ) {
            *flags |= FPCR_UNF | FPCR_INE;
            return ((uint64_t)v.sign << 63);
        }

        int shift = min_exp - v.exp;
        if (shift >= 63) {
            *flags |= FPCR_UNF | FPCR_INE;
            int up = should_round_up(v.sign, rm, 0, 0, 1);
            if (!up) {
                return ((uint64_t)v.sign << 63);
            }
            v.mant = 1ULL << drop_bits;
            v.exp  = min_exp;
        } else {
            uint64_t lost_mask = (1ULL << shift) - 1;
            uint64_t sticky = (v.mant & lost_mask) ? 1ULL : 0ULL;
            v.mant = (v.mant >> shift) | sticky;
            v.exp  = min_exp;

            /* Round subnormal */
            uint64_t round_mask = (1ULL << drop_bits) - 1;
            uint64_t rem = v.mant & round_mask;
            uint64_t guard = (rem >> (drop_bits - 1)) & 1ULL;
            uint64_t st2 = (rem & ((1ULL << (drop_bits - 1)) - 1)) ? 1ULL : 0ULL;
            uint64_t lsb = (v.mant >> drop_bits) & 1ULL;

            /*
             * IEEE-754 / AARM Underflow definition:
             * If Underflow trap is enabled (FPCR_UNFD == 0), tiny results trigger UNF
             * before rounding; if masked (FPCR_UNFD == 1), UNF triggers only if inexact.
             */
            if (rem != 0 || !(fpcr & FPCR_UNFD)) {
                *flags |= FPCR_UNF;
            }
            if (rem != 0) {
                *flags |= FPCR_INE;
            }

            if (should_round_up(v.sign, rm, lsb, guard, st2)) {
                v.mant += (1ULL << drop_bits);
            }
            uint64_t sig = v.mant >> drop_bits;
            if (sig == 0) {
                return ((uint64_t)v.sign << 63);
            }
            if (sig >= (1ULL << frac_bits)) {
                /* Rounded up into smallest normal */
                uint64_t biased = (uint64_t)(min_exp + 1023);
                uint64_t frac = sig & ((1ULL << frac_bits) - 1);
                return ((uint64_t)v.sign << 63) | (biased << 52) | (frac << (52 - frac_bits));
            }
            return ((uint64_t)v.sign << 63) | (sig << (52 - frac_bits));
        }
    }

    /* Normal rounding */
    uint64_t round_mask = (1ULL << drop_bits) - 1;
    uint64_t rem = v.mant & round_mask;
    if (rem) {
        *flags |= FPCR_INE;
        uint64_t guard = (rem >> (drop_bits - 1)) & 1ULL;
        uint64_t sticky = (rem & ((1ULL << (drop_bits - 1)) - 1)) ? 1ULL : 0ULL;
        uint64_t lsb = (v.mant >> drop_bits) & 1ULL;
        if (should_round_up(v.sign, rm, lsb, guard, sticky)) {
            v.mant += (1ULL << drop_bits);
            if (v.mant & (1ULL << 63)) {
                v.mant >>= 1;
                v.exp += 1;
            }
        }
    }

    /* Overflow check */
    if (v.exp > max_exp) {
        *flags |= FPCR_OVF | FPCR_INE;
        int to_inf = (rm == RM_NEAREST) ||
                     (rm == RM_PLUS_INF && v.sign == 0) ||
                     (rm == RM_MINUS_INF && v.sign != 0);
        if (to_inf) {
            return ((uint64_t)v.sign << 63) | (0x7FFULL << 52);
        }
        uint64_t biased = (uint64_t)(max_exp + 1023);
        uint64_t max_frac = ((1ULL << frac_bits) - 1) << (52 - frac_bits);
        return ((uint64_t)v.sign << 63) | (biased << 52) | max_frac;
    }

    uint64_t biased = (uint64_t)(v.exp + 1023);
    uint64_t frac = (v.mant >> drop_bits) & ((1ULL << frac_bits) - 1);
    return ((uint64_t)v.sign << 63) | (biased << 52) | (frac << (52 - frac_bits));
}

static fp_unpacked_t fp_add_sub(fp_unpacked_t a, fp_unpacked_t b, int is_sub, uint64_t rm, uint64_t *flags)
{
    fp_unpacked_t res = { CLS_ZERO, 0, 0, 0 };
    if (is_sub) b.sign ^= 1;

    if (is_nan(a.cls) || is_nan(b.cls)) {
        return propagate_nan(a, b, flags);
    }
    if (a.cls == CLS_INF && b.cls == CLS_INF) {
        if (a.sign != b.sign) {
            *flags |= FPCR_INV;
            res.cls = CLS_QNAN;
            res.sign = 1;
            res.mant = (1ULL << 61);
            return res;
        }
        return a;
    }
    if (a.cls == CLS_INF) return a;
    if (b.cls == CLS_INF) return b;
    if (a.cls == CLS_ZERO && b.cls == CLS_ZERO) {
        res.cls = CLS_ZERO;
        res.sign = (a.sign == b.sign) ? a.sign : (rm == RM_MINUS_INF ? 1 : 0);
        return res;
    }
    if (a.cls == CLS_ZERO) return b;
    if (b.cls == CLS_ZERO) return a;

    if (a.exp < b.exp || (a.exp == b.exp && a.mant < b.mant)) {
        fp_unpacked_t tmp = a; a = b; b = tmp;
    }

    int32_t diff = a.exp - b.exp;
    uint64_t ma = a.mant;
    uint64_t mb = b.mant;
    uint64_t sticky;

    if (diff >= 63) {
        sticky = (mb != 0) ? 1ULL : 0ULL;
        mb = 0;
    } else if (diff > 0) {
        uint64_t mask = (1ULL << diff) - 1;
        sticky = (mb & mask) ? 1ULL : 0ULL;
        mb = (mb >> diff) | sticky;
    }

    res.cls = CLS_FINITE;
    res.sign = a.sign;
    res.exp = a.exp;

    if (a.sign == b.sign) {
        res.mant = ma + mb;
        if (res.mant & (1ULL << 63)) {
            uint64_t st = res.mant & 1ULL;
            res.mant = (res.mant >> 1) | st;
            res.exp += 1;
        }
    } else {
        res.mant = ma - mb;
        if (res.mant == 0) {
            res.cls = CLS_ZERO;
            res.sign = (rm == RM_MINUS_INF) ? 1 : 0;
        }
    }
    return res;
}

static fp_unpacked_t fp_mul(fp_unpacked_t a, fp_unpacked_t b, uint64_t *flags)
{
    fp_unpacked_t res = { CLS_ZERO, a.sign ^ b.sign, 0, 0 };
    if (is_nan(a.cls) || is_nan(b.cls)) {
        return propagate_nan(a, b, flags);
    }
    if ((a.cls == CLS_INF && b.cls == CLS_ZERO) || (a.cls == CLS_ZERO && b.cls == CLS_INF)) {
        *flags |= FPCR_INV;
        res.cls = CLS_QNAN;
        res.sign = 1;
        res.mant = (1ULL << 61);
        return res;
    }
    if (a.cls == CLS_INF || b.cls == CLS_INF) {
        res.cls = CLS_INF;
        return res;
    }
    if (a.cls == CLS_ZERO || b.cls == CLS_ZERO) {
        res.cls = CLS_ZERO;
        return res;
    }

    __uint128_t prod = (__uint128_t)a.mant * (__uint128_t)b.mant;
    res.cls = CLS_FINITE;
    res.exp = a.exp + b.exp;
    if (prod & ((__uint128_t)1 << 125)) {
        uint64_t sticky = (prod & (((__uint128_t)1 << 63) - 1)) ? 1ULL : 0ULL;
        res.mant = (uint64_t)(prod >> 63) | sticky;
        res.exp += 1;
    } else {
        uint64_t sticky = (prod & (((__uint128_t)1 << 62) - 1)) ? 1ULL : 0ULL;
        res.mant = (uint64_t)(prod >> 62) | sticky;
    }
    return res;
}

static fp_unpacked_t fp_div(fp_unpacked_t a, fp_unpacked_t b, uint64_t *flags)
{
    fp_unpacked_t res = { CLS_ZERO, a.sign ^ b.sign, 0, 0 };
    if (is_nan(a.cls) || is_nan(b.cls)) {
        return propagate_nan(a, b, flags);
    }
    if ((a.cls == CLS_ZERO && b.cls == CLS_ZERO) || (a.cls == CLS_INF && b.cls == CLS_INF)) {
        *flags |= FPCR_INV;
        res.cls = CLS_QNAN;
        res.sign = 1;
        res.mant = (1ULL << 61);
        return res;
    }
    if (b.cls == CLS_ZERO) {
        *flags |= FPCR_DZE;
        res.cls = CLS_INF;
        return res;
    }
    if (a.cls == CLS_ZERO || b.cls == CLS_INF) {
        res.cls = CLS_ZERO;
        return res;
    }

    __uint128_t num = (__uint128_t)a.mant << 62;
    __uint128_t quot = num / (__uint128_t)b.mant;
    __uint128_t rem  = num % (__uint128_t)b.mant;

    res.cls = CLS_FINITE;
    res.exp = a.exp - b.exp;
    if (quot & ((__uint128_t)1 << 63)) {
        uint64_t sticky = ((quot & 1) || rem != 0) ? 1ULL : 0ULL;
        res.mant = (uint64_t)(quot >> 1) | sticky;
        res.exp += 1;
    } else {
        res.mant = (uint64_t)quot | (rem != 0 ? 1ULL : 0ULL);
    }
    return res;
}

static fp_unpacked_t fp_sqrt(fp_unpacked_t b, uint64_t *flags)
{
    fp_unpacked_t res = { CLS_ZERO, b.sign, 0, 0 };
    if (is_nan(b.cls)) {
        return propagate_nan(b, b, flags);
    }
    if (b.cls == CLS_ZERO) return b;
    if (b.sign) {
        *flags |= FPCR_INV;
        res.cls = CLS_QNAN;
        res.sign = 1;
        res.mant = (1ULL << 61);
        return res;
    }
    if (b.cls == CLS_INF) return b;

    int32_t exp = b.exp;
    __uint128_t val = (__uint128_t)b.mant << 62;
    if (exp & 1) {
        val <<= 1;
        exp -= 1;
    }
    __uint128_t root = 0;
    __uint128_t bit = (__uint128_t)1 << 124;
    while (bit > val) bit >>= 2;
    while (bit != 0) {
        if (val >= root + bit) {
            val -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }

    res.cls = CLS_FINITE;
    res.sign = 0;
    res.exp = exp >> 1;
    res.mant = (uint64_t)root | (val != 0 ? 1ULL : 0ULL);
    return res;
}

/*
 * AARM-compliant Float -> Int64 conversion (CVTTQ / CVTSQ):
 * - Applies active rounding mode (dynamic FPCR, /c chopped, /m -inf, /d +inf)
 * - NaN / Inf raises FPCR_INV and produces 0
 * - Out-of-range finite values raise FPCR_IOV | FPCR_INE and wrap low 64 bits
 */
static uint64_t fp_to_int64(fp_unpacked_t b, uint64_t rm, uint64_t *flags)
{
    if (is_nan(b.cls) || b.cls == CLS_INF) {
        *flags |= FPCR_INV;
        return 0;
    }
    if (b.cls == CLS_ZERO) {
        return 0;
    }

    /* Magnitude < 1.0 (exp < 0) */
    if (b.exp < 0) {
        *flags |= FPCR_INE;
        int shift = -b.exp;
        uint64_t guard = (shift == 1) ? 1ULL : 0ULL;
        uint64_t sticky = (shift > 1 || (b.mant & ((1ULL << 62) - 1)) != 0) ? 1ULL : 0ULL;
        if (should_round_up(b.sign, rm, 0, guard, sticky)) {
            return b.sign ? ~0ULL : 1ULL;
        }
        return 0;
    }

    /* Exponent >= 64: guaranteed integer overflow (64+ integer bits) */
    if (b.exp >= 64) {
        *flags |= FPCR_INV | FPCR_IOV | FPCR_INE;
        if (b.exp >= 127) {
            return 0;
        }
        /* Shift left to extract the low 64 bits of the truncated integer magnitude */
        int lshift = b.exp - 62;
        uint64_t mag = (lshift >= 64) ? 0ULL : (b.mant << lshift);
        return b.sign ? (0ULL - mag) : mag;
    }

    /* 0 <= b.exp <= 63: extract integer magnitude and round fractional bits */
    int shift = 62 - b.exp;
    uint64_t mag = (shift == 0) ? b.mant : (b.mant >> shift);

    if (shift > 0) {
        uint64_t rem_mask = (1ULL << shift) - 1;
        uint64_t rem = b.mant & rem_mask;
        if (rem != 0) {
            *flags |= FPCR_INE;
            uint64_t guard = (rem >> (shift - 1)) & 1ULL;
            uint64_t sticky = (shift > 1 && (rem & ((1ULL << (shift - 1)) - 1)) != 0) ? 1ULL : 0ULL;
            uint64_t lsb = mag & 1ULL;
            if (should_round_up(b.sign, rm, lsb, guard, sticky)) {
                mag += 1;
            }
        }
    }

    /* Check signed 64-bit bounds after rounding */
    if (!b.sign) {
        if (mag > 0x7FFFFFFFFFFFFFFFULL) {
            *flags |= FPCR_INV | FPCR_IOV | FPCR_INE;
        }
        return mag;
    } else {
        if (mag > 0x8000000000000000ULL) {
            *flags |= FPCR_INV | FPCR_IOV | FPCR_INE;
        }
        return 0ULL - mag;
    }
}

static fp_unpacked_t int64_to_fp(uint64_t vb)
{
    fp_unpacked_t res = { CLS_ZERO, 0, 0, 0 };
    int64_t q = (int64_t)vb;
    if (q == 0) return res;
    uint64_t mag;
    if (q < 0) {
        res.sign = 1;
        mag = 0ULL - (uint64_t)q;
    } else {
        mag = (uint64_t)q;
    }
    int lz = clz64(mag);
    res.cls = CLS_FINITE;
    res.exp = 63 - lz;
    res.mant = (lz == 0) ? ((mag >> 1) | (mag & 1ULL)) : (mag << (lz - 1));
    return res;
}

static inline int is_op_cvtst(uint32_t fn, uint32_t base_fn)
{
    return (base_fn == FUNC_CVTST) || ((fn & FUNC_CVTST_S_MASK) == FUNC_CVTST_S);
}

static void complete_single_insn(uint32_t insn, uint64_t fpcr, uint64_t *fpregs,
                                 uint64_t *new_flags, uint64_t *sig_flags)
{
    uint32_t op   = (insn >> 26) & 0x3F;
    uint32_t fa   = (insn >> 21) & 0x1F;
    uint32_t fb   = (insn >> 16) & 0x1F;
    uint32_t fc   = insn & 0x1F;
    uint32_t fn   = (insn >> 5) & 0x7FF;

    uint64_t fpcr_rm  = (fpcr & FPCR_DYN_MASK) >> FPCR_DYN_SHIFT;
    uint32_t base_fn  = fn & FLTI_FUNC_MASK;
    uint32_t insn_rm  = (fn >> 6) & 3U;
    uint64_t eff_rm   = (op == OP_FLTI) ?
        (insn_rm == 0 ? RM_CHOPPED :
         insn_rm == 1 ? RM_MINUS_INF :
         insn_rm == 3 ? RM_PLUS_INF : fpcr_rm) : fpcr_rm;

    uint64_t va = (fa == 31) ? 0ULL : fpregs[fa];
    uint64_t vb = (fb == 31) ? 0ULL : fpregs[fb];

    int is_src_single = (op == OP_ITFP && base_fn == FUNC_SQRTS) ||
                        (op == OP_FLTI && (base_fn <= FUNC_CVTSQ || is_op_cvtst(fn, base_fn)));

    fp_unpacked_t ua = is_src_single ? unpack_s_reg(va, fpcr) : unpack_t_reg(va, fpcr);
    fp_unpacked_t ub = is_src_single ? unpack_s_reg(vb, fpcr) : unpack_t_reg(vb, fpcr);
    uint64_t insn_flags = 0;
    uint64_t result;

    if (op == OP_FLTL) {
        uint32_t fltl_base = fn & 0x03F;
        if (fltl_base == FUNC_CPYS) {
            result = (va & (1ULL << 63)) | (vb & ~(1ULL << 63));
        } else if (fltl_base == FUNC_CPYSN) {
            result = ((va ^ (1ULL << 63)) & (1ULL << 63)) | (vb & ~(1ULL << 63));
        } else if (fltl_base == FUNC_CPYSE) {
            result = (va & (0xFFFULL << 52)) | (vb & ~(0xFFFULL << 52));
        } else if (fltl_base == FUNC_CVTQL) {
            int32_t i32 = (int32_t)vb;
            if ((int64_t)i32 != (int64_t)vb) {
                insn_flags |= FPCR_IOV | FPCR_INE;
            }
            result = (((uint64_t)(uint32_t)i32 & 0xC0000000ULL) << 32) |
                     (((uint64_t)(uint32_t)i32 & 0x3FFFFFFFULL) << 29);
        } else {
            return;
        }
    } else if (op == OP_ITFP) {
        if (base_fn == FUNC_SQRTS) {
            result = pack_fp(fp_sqrt(ub, &insn_flags), 1, eff_rm, fpcr, &insn_flags);
        } else if (base_fn == FUNC_SQRTT) {
            result = pack_fp(fp_sqrt(ub, &insn_flags), 0, eff_rm, fpcr, &insn_flags);
        } else {
            return;
        }
    } else {
        switch (base_fn) {
        case FUNC_ADDS:  result = pack_fp(fp_add_sub(ua, ub, 0, eff_rm, &insn_flags), 1, eff_rm, fpcr, &insn_flags); break;
        case FUNC_SUBS:  result = pack_fp(fp_add_sub(ua, ub, 1, eff_rm, &insn_flags), 1, eff_rm, fpcr, &insn_flags); break;
        case FUNC_MULS:  result = pack_fp(fp_mul(ua, ub, &insn_flags), 1, eff_rm, fpcr, &insn_flags); break;
        case FUNC_DIVS:  result = pack_fp(fp_div(ua, ub, &insn_flags), 1, eff_rm, fpcr, &insn_flags); break;
        case FUNC_ADDT:  result = pack_fp(fp_add_sub(ua, ub, 0, eff_rm, &insn_flags), 0, eff_rm, fpcr, &insn_flags); break;
        case FUNC_SUBT:  result = pack_fp(fp_add_sub(ua, ub, 1, eff_rm, &insn_flags), 0, eff_rm, fpcr, &insn_flags); break;
        case FUNC_MULT:  result = pack_fp(fp_mul(ua, ub, &insn_flags), 0, eff_rm, fpcr, &insn_flags); break;
        case FUNC_DIVT:  result = pack_fp(fp_div(ua, ub, &insn_flags), 0, eff_rm, fpcr, &insn_flags); break;
        case FUNC_CMPSUN:
        case FUNC_CMPTUN:
            if (ua.cls == CLS_SNAN || ub.cls == CLS_SNAN) {
                insn_flags |= FPCR_INV;
            }
            result = (is_nan(ua.cls) || is_nan(ub.cls)) ? 0x4000000000000000ULL : 0ULL;
            break;
        case FUNC_CMPSEQ:
        case FUNC_CMPTEQ:
            if (ua.cls == CLS_SNAN || ub.cls == CLS_SNAN) {
                insn_flags |= FPCR_INV;
            }
            if (is_nan(ua.cls) || is_nan(ub.cls)) result = 0ULL;
            else if (ua.cls == CLS_ZERO && ub.cls == CLS_ZERO) result = 0x4000000000000000ULL;
            else result = (ua.cls == ub.cls && ua.sign == ub.sign && ua.exp == ub.exp && ua.mant == ub.mant) ? 0x4000000000000000ULL : 0ULL;
            break;
        case FUNC_CMPSLT:
        case FUNC_CMPSLE:
        case FUNC_CMPTLT:
        case FUNC_CMPTLE: {
            int is_le = (base_fn == FUNC_CMPSLE || base_fn == FUNC_CMPTLE);
            if (is_nan(ua.cls) || is_nan(ub.cls)) {
                insn_flags |= FPCR_INV;
                result = 0ULL;
            } else if (ua.cls == CLS_ZERO && ub.cls == CLS_ZERO) {
                result = is_le ? 0x4000000000000000ULL : 0ULL;
            } else {
                int less;
                if (ua.sign != ub.sign) less = (ua.sign > ub.sign);
                else if (ua.cls != ub.cls) less = ua.sign ? (ua.cls > ub.cls) : (ua.cls < ub.cls);
                else if (ua.exp != ub.exp) less = ua.sign ? (ua.exp > ub.exp) : (ua.exp < ub.exp);
                else if (ua.mant != ub.mant) less = ua.sign ? (ua.mant > ub.mant) : (ua.mant < ub.mant);
                else less = is_le;
                result = less ? 0x4000000000000000ULL : 0ULL;
            }
            break;
        }
        case FUNC_CVTST:
        case FUNC_CVTTS:
            if (is_op_cvtst(fn, base_fn)) {
                result = pack_fp(ub, 0, eff_rm, fpcr, &insn_flags);
            } else {
                result = pack_fp(ub, 1, eff_rm, fpcr, &insn_flags);
            }
            break;
        case FUNC_CVTSQ:
        case FUNC_CVTTQ:
            result = fp_to_int64(ub, eff_rm, &insn_flags);
            break;
        case FUNC_CVTQS:
            result = pack_fp(int64_to_fp(vb), 1, eff_rm, fpcr, &insn_flags);
            break;
        case FUNC_CVTQT:
            result = pack_fp(int64_to_fp(vb), 0, eff_rm, fpcr, &insn_flags);
            break;
        default:
            return;
        }
    }

    if (fc != 31) {
        fpregs[fc] = result;
    }

    *new_flags |= insn_flags;

    /*
     * Map FPCR exception bits (bits 56:52) to FE_* bits (bits 4:0) and check
     * against __alpha_fe_enabled (set by feenableexcept / fedisableexcept).
     */
    uint32_t trap_mod   = fn & FUNC_TRAP_MASK;
    int      fe_raised  = (int)((insn_flags >> 52) & 0x1F);
    int      fe_trapped = fe_raised & __alpha_fe_enabled;

    if (fe_trapped & 0x01) *sig_flags |= FPCR_INV;
    if (fe_trapped & 0x02) *sig_flags |= FPCR_DZE;
    if (fe_trapped & 0x04) *sig_flags |= FPCR_OVF;
    if (fe_trapped & 0x08) *sig_flags |= FPCR_UNF;
    if ((fe_trapped & 0x10) && ((trap_mod & 0x200) || (trap_mod & FUNC_TRAP_SWC))) {
        *sig_flags |= FPCR_INE;
    }
    if ((insn_flags & FPCR_IOV) && (trap_mod & 0x100)) {
        *sig_flags |= FPCR_IOV;
    }
}

static int map_sigfpe_code(uint64_t sig_flags)
{
    if (sig_flags & FPCR_INV) return FPE_FLTINV;
    if (sig_flags & FPCR_DZE) return FPE_FLTDIV;
    if (sig_flags & FPCR_OVF) return FPE_FLTOVF;
    if (sig_flags & FPCR_IOV) return FPE_INTOVF;
    if (sig_flags & FPCR_UNF) return FPE_FLTUND;
    if (sig_flags & FPCR_INE) return FPE_FLTRES;
    return 0;
}

/*
 * Completes faulting IEEE-754 instruction(s) in the entArith trap shadow.
 *
 * Returns:
 *   0           -> All exceptions masked/completed; resume user execution at fault_pc.
 *   FPE_FLT*    -> Unmasked IEEE-754 exception occurred; deliver SIGFPE with this si_code.
 */
int alpha_ieee_complete(uint64_t fault_pc, uint64_t exc_sum, uint64_t reg_mask, uint64_t *fpregs);

int alpha_ieee_complete(uint64_t fault_pc, uint64_t exc_sum, uint64_t reg_mask, uint64_t *fpregs)
{
    uint64_t fpcr      = fpregs[31];
    uint64_t new_flags = 0;
    uint64_t sig_flags = 0;

    (void)exc_sum;

    if (fault_pc < 0x200000ULL) {
        return 0;
    }

    const uint32_t *pc = (const uint32_t *)(uintptr_t)fault_pc;

    /*
     * 1. Scan backward to find the start of the basic-block trap shadow,
     *    halting at TRAPB, any branch/jump instruction, or 16 instructions.
     */
    int start_offset = 0;
    for (int i = 1; i <= 16; i++) {
        uint32_t insn = *(pc - i);
        uint32_t op   = (insn >> 26) & 0x3F;
        if (op == OP_MISC && (insn & 0xFFFF) == MISC_TRAPB && i > 1) {
            break;
        }
        if (is_branch_opcode(op) && i > 1) {
            break;
        }
        start_offset = i;
    }

    if (start_offset == 0) {
        return 0;
    }

    /*
     * 2. Replay forward from oldest instruction to newest:
     *    - If reg_mask != 0, complete every FP instruction whose destination
     *      register fc appears in pending_mask (and clear its bit as we go,
     *      or if multiple instructions in the shadow write the same fc,
     *      forward order ensures the later dependent instruction sees the
     *      completed result of the earlier one).
     *    - If reg_mask == 0 (e.g., fault delivered with empty register summary),
     *      complete the most recent FP instruction before fault_pc.
     */
    if (reg_mask == 0) {
        for (int i = 1; i <= start_offset; i++) {
            uint32_t insn = *(pc - i);
            uint32_t op   = (insn >> 26) & 0x3F;
            if (op == OP_FLTI || op == OP_ITFP || op == OP_FLTL) {
                complete_single_insn(insn, fpcr, fpregs, &new_flags, &sig_flags);
                break;
            }
        }
    } else {
        for (int i = start_offset; i >= 1; i--) {
            uint32_t insn = *(pc - i);
            uint32_t op   = (insn >> 26) & 0x3F;
            uint32_t fc   = insn & 0x1F;

            if ((op == OP_FLTI || op == OP_ITFP || op == OP_FLTL) &&
                (reg_mask & (1ULL << fc))) {
                complete_single_insn(insn, fpcr, fpregs, &new_flags, &sig_flags);
            }
        }
    }

    if (new_flags) {
        fpregs[31] = fpcr | new_flags | FPCR_SUM;
    }

    return map_sigfpe_code(sig_flags);
}
