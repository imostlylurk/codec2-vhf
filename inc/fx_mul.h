/* fx_mul.h - 32-bit-only multiply primitives for targets whose hardware
 * multiply is 32x32 -> LOW 32 only (C-SKY CK803S: `mult`, no UMULL, no mulhi).
 *
 * Every helper here produces bit-identical results to the corresponding
 * (int64_t)a * b expression, so it is a drop-in replacement for the libgcc
 * __muldi3 calls that dominate the codec on CK803S (~33 guest instructions
 * per call, including the bsr/rts).  Validated exhaustively-ish on host and
 * on the target against the libgcc reference: csky/fx_mul_test.c and
 * csky/tiny/fx.c.
 *
 * Derivation of fx_mulhi (a0,b0 unsigned low halves; a1,b1 arithmetic highs):
 *   a*b = a1*b1*2^32 + (a1*b0 + a0*b1)*2^16 + a0*b0
 *   a0*b0 = Lh*2^16 + Ll   with 0 <= Ll < 2^16, so Ll never affects hi
 *   U = a1*b0 = Uh*2^16 + Ul, V = a0*b1 = Vh*2^16 + Vl  (Ul,Vl unsigned low
 *   16, Uh,Vh arithmetic high; U == Uh*2^16 + Ul exactly even for U < 0)
 *   hi = a1*b1 + Uh + Vh + floor((Ul + Vl + Lh) / 2^16)
 * Ranges: |a1*b0| <= 32768*65535 < 2^31 and |a0*b1| likewise, a1*b1 <= 2^30,
 * Ul+Vl+Lh < 2^17.  No sub-expression overflows int32.
 */
#ifndef FX_MUL_H
#define FX_MUL_H

#include <stdint.h>

/* high 32 bits of the signed 64-bit product a*b */
static inline int32_t fx_mulhi(int32_t a, int32_t b)
{
    int32_t a1 = a >> 16;
    int32_t b1 = b >> 16;
    uint32_t a0 = (uint32_t)a & 0xFFFFu;
    uint32_t b0 = (uint32_t)b & 0xFFFFu;
    int32_t U = a1 * (int32_t)b0;
    int32_t V = (int32_t)a0 * b1;
    uint32_t Lh = (a0 * b0) >> 16;
    uint32_t mid = ((uint32_t)U & 0xFFFFu) + ((uint32_t)V & 0xFFFFu) + Lh;
    return a1 * b1 + (U >> 16) + (V >> 16) + (int32_t)(mid >> 16);
}

/* low 32 bits of ((hi:lo) >> s), arithmetic, 0 <= s <= 63 */
static inline int32_t fx_shr64(int32_t hi, uint32_t lo, unsigned s)
{
    if (s == 0)
        return (int32_t)lo;
    if (s == 32)
        return hi;
    if (s < 32)
        return (int32_t)(((uint32_t)hi << (32 - s)) | (lo >> s));
    return hi >> (s - 32);
}

/* (x * c) >> s for a 16-bit magnitude factor, |c| <= 32768 and 0 <= s <= 16:
 * two hardware multiplies instead of the four that fx_mulhi needs, because
 * only the low half of x has to be multiplied at full width,
 *   floor(x*c / 2^s) = (x>>16)*c*2^(16-s) + floor((x & 0xFFFF)*c / 2^s).
 * Use for Q15 windows, gains and notch coefficients.  NOT valid for a general
 * 32-bit factor: (x>>16)*c overflows once |c| > 65536/2 ... i.e. it needs
 * |c| <= 2^16.  Form due to the c2fx project (c2fx_mulshr16_split); checked
 * against the int64 reference over 211,150,980 edge and random operands. */
static inline int32_t fx_mpy16_shr(int32_t x, int32_t c, unsigned s)
{
    return (int32_t)(((uint32_t)((x >> 16) * c) << (16 - s)) +
                     (uint32_t)(((int32_t)(x & 0xFFFF) * c) >> s));
}

/* low 32 bits of ((int64_t)a * b) >> s, for 0 <= s <= 63.
 * s > 32 is legal and happens (NLP block-floating-point shift runs to 48),
 * so the shift goes through fx_shr64 rather than a hand-rolled 32 - s. */
static inline int32_t fx_mpy_shr(int32_t a, int32_t b, unsigned s)
{
    uint32_t lo = (uint32_t)a * (uint32_t)b;
    if (s == 0)
        return (int32_t)lo;
    return fx_shr64(fx_mulhi(a, b), lo, s);
}

/* Q31 product: (int32_t)(((int64_t)a * b) >> 31) */
static inline int32_t fx_mpy_q31(int32_t a, int32_t b)
{
    return fx_mpy_shr(a, b, 31);
}

/* low 32 bits of ((int64_t)a*b - (int64_t)c*d) >> s, 0 <= s <= 63 */
static inline int32_t fx_mpy2_shr(int32_t a, int32_t b, int32_t c, int32_t d, unsigned s)
{
    uint32_t lo1 = (uint32_t)a * (uint32_t)b;
    uint32_t lo2 = (uint32_t)c * (uint32_t)d;
    uint32_t lo = lo1 - lo2;
    if (s == 0)
        return (int32_t)lo;
    return fx_shr64(fx_mulhi(a, b) - fx_mulhi(c, d) - (int32_t)(lo1 < lo2), lo, s);
}

/* low 32 bits of ((int64_t)a*b + (int64_t)c*d) >> s, 0 <= s <= 63 */
static inline int32_t fx_mpy2p_shr(int32_t a, int32_t b, int32_t c, int32_t d, unsigned s)
{
    uint32_t lo1 = (uint32_t)a * (uint32_t)b;
    uint32_t lo2 = (uint32_t)c * (uint32_t)d;
    uint32_t lo = lo1 + lo2;
    if (s == 0)
        return (int32_t)lo;
    return fx_shr64(fx_mulhi(a, b) + fx_mulhi(c, d) + (int32_t)(lo < lo1), lo, s);
}

/* 64-bit accumulator built from a 32-bit pair; use when a loop sums products
 * and only shifts at the end. */
typedef struct {
    uint32_t lo;
    int32_t hi;
} fx_acc;

static inline void fx_acc_zero(fx_acc *a)
{
    a->lo = 0;
    a->hi = 0;
}

static inline void fx_acc_addmul(fx_acc *a, int32_t x, int32_t y)
{
    uint32_t lo = (uint32_t)a->lo + (uint32_t)x * (uint32_t)y;
    a->hi += fx_mulhi(x, y) + (int32_t)(lo < a->lo);
    a->lo = lo;
}

static inline void fx_acc_add(fx_acc *a, uint32_t lo, int32_t hi)
{
    uint32_t s = a->lo + lo;
    a->hi += hi + (int32_t)(s < a->lo);
    a->lo = s;
}

static inline int32_t fx_acc_shr(const fx_acc *a, unsigned s)
{
    return fx_shr64(a->hi, a->lo, s);
}

#endif /* FX_MUL_H */
