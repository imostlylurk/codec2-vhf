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

/* These helpers only beat a libgcc call if the compiler actually emits them
 * inline: at -Os GCC on CK803S kept fx_mulhi out-of-line, and the bsr/rts plus
 * register save-restore turned a -140k instruction win from removing __muldi3
 * into a -3 % net, because fx_mulhi itself became the hot function.  Forcing
 * inline costs text size and buys the whole saving back. */
#if defined(__GNUC__)
#define FX_INLINE static inline __attribute__((always_inline))
#else
#define FX_INLINE static inline
#endif

/* high 32 bits of the signed 64-bit product a*b */
FX_INLINE int32_t fx_mulhi(int32_t a, int32_t b)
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
FX_INLINE int32_t fx_shr64(int32_t hi, uint32_t lo, unsigned s)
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
FX_INLINE int32_t fx_mpy16_shr(int32_t x, int32_t c, unsigned s)
{
    return (int32_t)(((uint32_t)((x >> 16) * c) << (16 - s)) +
                     (uint32_t)(((int32_t)(x & 0xFFFF) * c) >> s));
}

/* low 32 bits of ((int64_t)a * b) >> s, for 0 <= s <= 63.
 * s > 32 is legal and happens (NLP block-floating-point shift runs to 48),
 * so the shift goes through fx_shr64 rather than a hand-rolled 32 - s. */
FX_INLINE int32_t fx_mpy_shr(int32_t a, int32_t b, unsigned s)
{
    uint32_t lo = (uint32_t)a * (uint32_t)b;
    if (s == 0)
        return (int32_t)lo;
    return fx_shr64(fx_mulhi(a, b), lo, s);
}

/* Q31 product: (int32_t)(((int64_t)a * b) >> 31) */
FX_INLINE int32_t fx_mpy_q31(int32_t a, int32_t b)
{
    return fx_mpy_shr(a, b, 31);
}

/* low 32 bits of ((int64_t)a*b - (int64_t)c*d) >> s, 0 <= s <= 63 */
FX_INLINE int32_t fx_mpy2_shr(int32_t a, int32_t b, int32_t c, int32_t d, unsigned s)
{
    uint32_t lo1 = (uint32_t)a * (uint32_t)b;
    uint32_t lo2 = (uint32_t)c * (uint32_t)d;
    uint32_t lo = lo1 - lo2;
    if (s == 0)
        return (int32_t)lo;
    return fx_shr64(fx_mulhi(a, b) - fx_mulhi(c, d) - (int32_t)(lo1 < lo2), lo, s);
}

/* low 32 bits of ((int64_t)a*b + (int64_t)c*d) >> s, 0 <= s <= 63 */
FX_INLINE int32_t fx_mpy2p_shr(int32_t a, int32_t b, int32_t c, int32_t d, unsigned s)
{
    uint32_t lo1 = (uint32_t)a * (uint32_t)b;
    uint32_t lo2 = (uint32_t)c * (uint32_t)d;
    uint32_t lo = lo1 + lo2;
    if (s == 0)
        return (int32_t)lo;
    return fx_shr64(fx_mulhi(a, b) + fx_mulhi(c, d) + (int32_t)(lo < lo1), lo, s);
}

/* full signed 64-bit product a*b, five multiplies (four for hi, one for lo).
 * GCC emits the (int64)hi << 32 | lo assembly as a register pair on 32-bit
 * targets; check with objdump that no __ashldi3 sneaks in at -Os. */
FX_INLINE int64_t fx_mul64(int32_t a, int32_t b)
{
    return ((int64_t)fx_mulhi(a, b) << 32) | (uint32_t)a * (uint32_t)b;
}

/* ((int64_t)a * b) >> s as a full int64, 0 <= s <= 63.  Use instead of
 * fx_mpy_shr() when the shifted product may not fit in int32 and the caller
 * accumulates it; fx_mpy_shr() only returns the low word. */
FX_INLINE int64_t fx_mpy_shr64(int32_t a, int32_t b, unsigned s)
{
    uint32_t lo = (uint32_t)a * (uint32_t)b;
    int32_t hi = fx_mulhi(a, b);
    int32_t rlo;
    int32_t rhi;
    if (s == 0)
    {
        rlo = (int32_t)lo;
        rhi = hi;
    }
    else if (s < 32)
    {
        rlo = (int32_t)(((uint32_t)hi << (32 - s)) | (lo >> s));
        rhi = hi >> s;
    }
    else if (s == 32)
    {
        rlo = hi;
        rhi = hi < 0 ? -1 : 0;
    }
    else
    {
        rlo = hi >> (s - 32);
        rhi = hi < 0 ? -1 : 0;
    }
    return ((int64_t)rhi << 32) | (uint32_t)rlo;
}

/* Full-width signed multiply, low 64 bits, wrapping exactly like a native 64-bit
 * multiply: three 32x32 products, because the ah*bh term lands entirely above
 * bit 63, and for the low 64 bits a 32x32 product reads the same signed or
 * unsigned (the difference is a multiple of 2^64).  This is what a libgcc
 * __muldi3 call computes, without the call: on CK803S the bsr/rts plus the
 * register save/restore is a third of the helper.  Prefer the narrower helpers
 * where the factors do fit int32 - they need one or two products, not three. */
FX_INLINE int64_t fx_mul64_wide(int64_t a, int64_t b)
{
    uint32_t al = (uint32_t)a, ah = (uint32_t)((uint64_t)a >> 32);
    uint32_t bl = (uint32_t)b, bh = (uint32_t)((uint64_t)b >> 32);
    uint32_t lo = al * bl;
    /* High half of the *unsigned* halves product.  fx_mulhi is the signed one
       and the two differ by the other factor whenever the first is negative -
       the first version of this helper used fx_mulhi directly and was wrong for
       any a or b with the top bit of its low half set (fx_mul64_wide is checked
       against the native multiply over structured and random 64-bit operands in
       test/muldi_equiv.c; that check is what caught this). */
    int32_t hi = fx_mulhi((int32_t)al, (int32_t)bl);
    if ((int32_t)al < 0)
        hi += (int32_t)bl;
    if ((int32_t)bl < 0)
        hi += (int32_t)al;
    uint32_t mid = (uint32_t)hi
                 + (uint32_t)fx_mul64((int32_t)ah, (int32_t)bl)
                 + (uint32_t)fx_mul64((int32_t)al, (int32_t)bh);
    return (int64_t)(((uint64_t)mid << 32) | lo);
}

/* ((int64_t)a * b) >> s where one factor is already wider than 32 bits.  The
 * fast path needs that factor to actually fit, which is a property of the
 * caller's scaling rather than of this helper, so it is checked and the rare
 * wide case falls back to libgcc. */
FX_INLINE int64_t fx_mpy_shr_wide(int64_t a, int32_t b, unsigned s)
{
    if (a >= INT32_MIN && a <= INT32_MAX)
        return fx_mpy_shr64((int32_t)a, b, s);
    /* Wide case: still no libgcc.  The multiply is fx_mul64_wide and the shift
       is done on the halves, because a variable 64-bit shift is itself a call
       (__ashrdi3) on this core. */
    int64_t p = fx_mul64_wide(a, (int64_t)b);
    int32_t phi = (int32_t)((uint64_t)p >> 32);
    uint32_t plo = (uint32_t)p;
    /* High word of (p >> s): the sign for s >= 32, not another shift of phi -
       (p >> s) >> 32 is p >> (s+32), which is out of the 64-bit range. */
    int32_t rh = (s < 32) ? (phi >> s) : (phi >> 31);
    return (int64_t)(((uint64_t)(uint32_t)rh << 32) | (uint32_t)fx_shr64(phi, plo, s));
}

/* x*x + y*y as a full int64, four multiplies.  This is the |FFT bin|^2 of the
 * synthesis envelope, computed once per bin per sub-frame. */
FX_INLINE int64_t fx_sqrsum64(int32_t x, int32_t y)
{
    uint32_t lo = (uint32_t)x * (uint32_t)x + (uint32_t)y * (uint32_t)y;
    int32_t hi = fx_mulhi(x, x) + fx_mulhi(y, y) + (int32_t)(lo < (uint32_t)x * (uint32_t)x);
    return ((int64_t)hi << 32) | lo;
}

/* (((int64_t)a * b) + rnd) >> s, low 32 bits, for the rounded-shift pattern
 * ((p + (p < 0 ? -r : r)) >> s) that the windowing code uses.  rnd is added as
 * a sign-extended 64-bit value, so it may be negative. */
FX_INLINE int32_t fx_mpy_rnd_shr(int32_t a, int32_t b, int32_t rnd, unsigned s)
{
    uint32_t lo = (uint32_t)a * (uint32_t)b;
    int32_t hi = fx_mulhi(a, b);
    uint32_t lo2 = lo + (uint32_t)rnd;
    int32_t hi2 = hi + (rnd >> 31) + (int32_t)(lo2 < lo);
    return fx_shr64(hi2, lo2, s);
}

/* 64-bit accumulator built from a 32-bit pair; use when a loop sums products
 * and only shifts at the end. */
typedef struct {
    uint32_t lo;
    int32_t hi;
} fx_acc;

FX_INLINE void fx_acc_zero(fx_acc *a)
{
    a->lo = 0;
    a->hi = 0;
}

FX_INLINE void fx_acc_addmul(fx_acc *a, int32_t x, int32_t y)
{
    uint32_t lo = (uint32_t)a->lo + (uint32_t)x * (uint32_t)y;
    a->hi += fx_mulhi(x, y) + (int32_t)(lo < a->lo);
    a->lo = lo;
}

FX_INLINE void fx_acc_add(fx_acc *a, uint32_t lo, int32_t hi)
{
    uint32_t s = a->lo + lo;
    a->hi += hi + (int32_t)(s < a->lo);
    a->lo = s;
}

/* acc += ((int64_t)x * y) >> s, exactly, keeping the full width of the shifted
 * product.  Use when a loop sums shifted products (Levinson's inner sum, the
 * Chebyshev evaluation) - truncating each term at s is the reference behaviour
 * and must not be deferred to a shift of the total. */
FX_INLINE void fx_acc_addmpy_shr(fx_acc *a, int32_t x, int32_t y, unsigned s)
{
    uint32_t lo = (uint32_t)x * (uint32_t)y;
    int32_t hi = fx_mulhi(x, y);
    int32_t rlo;
    int32_t rhi;
    if (s == 0)
    {
        rlo = (int32_t)lo;
        rhi = hi;
    }
    else if (s < 32)
    {
        rlo = (int32_t)(((uint32_t)hi << (32 - s)) | (lo >> s));
        rhi = hi >> s;
    }
    else
    {
        rlo = (s == 32) ? hi : (hi >> (s - 32));
        rhi = hi < 0 ? -1 : 0;
    }
    fx_acc_add(a, (uint32_t)rlo, rhi);
}

FX_INLINE int32_t fx_acc_shr(const fx_acc *a, unsigned s)
{
    return fx_shr64(a->hi, a->lo, s);
}
#endif /* FX_MUL_H */