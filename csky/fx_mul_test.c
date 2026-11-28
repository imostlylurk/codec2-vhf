/* High-word signed 32x32 multiply for CK803S (hw `mult` = 32x32 -> LOW 32
 * only, no UMULL, no mulhi).  Verify against the exact 64-bit reference.
 *
 * Derivation (a0,b0 unsigned low halves; a1,b1 arithmetic high halves):
 *   a = a1*2^16 + a0 ,  b = b1*2^16 + b0
 *   a*b = a1*b1*2^32 + (a1*b0 + a0*b1)*2^16 + a0*b0
 *   L = a0*b0 = Lh*2^16 + Ll  (0 <= Ll < 2^16)
 *   hi = a1*b1 + floor((a1*b0 + a0*b1 + Lh) / 2^16)
 * Split U = a1*b0 = Uh*2^16 + Ul and V = a0*b1 = Vh*2^16 + Vl (Ul,Vl the
 * unsigned low 16 bits, Uh,Vh the arithmetic high parts, so U == Uh*2^16+Ul
 * holds exactly for negative U too):
 *   hi = a1*b1 + Uh + Vh + floor((Ul + Vl + Lh)/2^16)
 * Ranges: |a1*b0| <= 32768*65535 < 2^31 (exact int32), |a0*b1| likewise,
 * a1*b1 <= 2^30, Ul+Vl+Lh < 3*65536 < 2^17.  No step overflows int32.
 */
#include <stdint.h>

static inline int32_t fx_mulhi(int32_t a, int32_t b)
{
    int32_t a1 = a >> 16;                          /* signed high      */
    int32_t b1 = b >> 16;
    uint32_t a0 = (uint32_t)a & 0xFFFFu;           /* unsigned low     */
    uint32_t b0 = (uint32_t)b & 0xFFFFu;
    int32_t U = a1 * (int32_t)b0;                  /* exact            */
    int32_t V = (int32_t)a0 * b1;                  /* exact            */
    uint32_t Lh = (a0 * b0) >> 16;
    uint32_t mid = ((uint32_t)U & 0xFFFFu) + ((uint32_t)V & 0xFFFFu) + Lh;
    return a1 * b1 + (U >> 16) + (V >> 16) + (int32_t)(mid >> 16);
}

/* ((int64_t)a * b) >> s   truncated to int32, for 0 <= s <= 32, no hw 64-bit.
 * Uses lo from hw mult plus hi above. */
static inline int32_t fx_mpy_shr(int32_t a, int32_t b, unsigned s)
{
    uint32_t lo = (uint32_t)a * (uint32_t)b;       /* low 32 (exact mod 2^32) */
    int32_t hi = fx_mulhi(a, b);
    if (s == 0)
        return (int32_t)lo;
    if (s == 32)
        return hi;
    return (int32_t)(((uint32_t)hi << (32 - s)) | (lo >> s));
}

/* (p1 - p2) >> s for two products; used by the FFT butterflies. */
static inline int32_t fx_mpy2_shr(int32_t a, int32_t b, int32_t c, int32_t d, unsigned s)
{
    uint32_t lo1 = (uint32_t)a * (uint32_t)b;
    uint32_t lo2 = (uint32_t)c * (uint32_t)d;
    int32_t hi1 = fx_mulhi(a, b);
    int32_t hi2 = fx_mulhi(c, d);
    uint32_t lo = lo1 - lo2;
    int32_t hi = hi1 - hi2 - (int32_t)(lo1 < lo2);  /* borrow            */
    if (s == 0)
        return (int32_t)lo;
    if (s == 32)
        return hi;
    return (int32_t)(((uint32_t)hi << (32 - s)) | (lo >> s));
}

#define REF_SHR(a, b, s) ((int32_t)(((int64_t)(a) * (int64_t)(b)) >> (s)))
#define REF_SHR2(a, b, c, d, s) ((int32_t)((((int64_t)(a) * (b)) - ((int64_t)(c) * (d))) >> (s)))

static uint32_t rng_s = 20261126u;
static uint32_t rnd(void)
{
    rng_s ^= rng_s << 13;
    rng_s ^= rng_s >> 17;
    rng_s ^= rng_s << 5;
    return rng_s;
}

#ifndef GUEST
#include <stdio.h>
int main(void)
{
    static const int32_t edge[] = {
        0, 1, -1, 2, -2, 0x7FFFFFFF, (int32_t)0x80000000, 0x7FFFFFFE,
        (int32_t)0x80000001, 65535, 65536, 65537, -65535, -65536, -65537,
        0x40000000, (int32_t)0xC0000000, 32767, 32768, -32767, -32768,
        0x00FF00FF, (int32_t)0xFF00FF00, 0x55555555, (int32_t)0xAAAAAAAA,
        (int32_t)0xFFFF0000, 0x0000FFFF, 0x7FFF0000, 1 << 30, -(1 << 30)
    };
    int ne = (int)(sizeof edge / sizeof edge[0]);
    long bad = 0, n = 0;
    /* edge x edge, all shifts */
    for (int i = 0; i < ne; i++)
        for (int j = 0; j < ne; j++)
            for (unsigned s = 0; s <= 32; s++) {
                n++;
                if (fx_mpy_shr(edge[i], edge[j], s) != REF_SHR(edge[i], edge[j], s)) {
                    if (bad < 5) printf("M1 a=%d b=%d s=%u got %d want %d\n", edge[i], edge[j], s,
                                        fx_mpy_shr(edge[i], edge[j], s), REF_SHR(edge[i], edge[j], s));
                    bad++;
                }
                n++;
                if (fx_mpy2_shr(edge[i], edge[j], edge[j], edge[i], s) != REF_SHR2(edge[i], edge[j], edge[j], edge[i], s))
                    bad++;
            }
    /* full sweeps of a for selected b */
    static const int32_t bs[] = { 0x7FFFFFFF, (int32_t)0x80000000, -1, 1, 65536,
                                  (int32_t)0xFFFF0000, 0x12345678, (int32_t)0xFEDCBA98 };
    for (unsigned k = 0; k < sizeof bs / sizeof bs[0]; k++)
        for (int64_t a = -(1 << 22); a < (1 << 22); a++) {
            n++;
            if (fx_mpy_shr((int32_t)a, bs[k], 31) != REF_SHR((int32_t)a, bs[k], 31)) bad++;
            n++;
            if (fx_mpy_shr((int32_t)a, bs[k], 16) != REF_SHR((int32_t)a, bs[k], 16)) bad++;
        }
    /* random */
    for (long i = 0; i < 8000000; i++) {
        int32_t a = (int32_t)rnd(), b = (int32_t)rnd();
        unsigned s = rnd() % 33;
        if ((i & 3) == 0) { a = (int32_t)(rnd() & 0xFFFF0000u); b = (int32_t)(rnd() & 0x0000FFFFu); }
        n++;
        if (fx_mpy_shr(a, b, s) != REF_SHR(a, b, s)) bad++;
        if (i & 1) {
            int32_t c = (int32_t)rnd(), d = (int32_t)rnd();
            unsigned s2 = rnd() % 33;
            n++;
            if (fx_mpy2_shr(a, b, c, d, s2) != REF_SHR2(a, b, c, d, s2)) bad++;
        }
    }
    printf("cases %ld  mismatches %ld\n", n, bad);
    return bad != 0;
}
#endif
