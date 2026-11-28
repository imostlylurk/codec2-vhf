/*
 * Fixed-point radix-2 FFT for codec2-vhf.
 *
 * Structure follows KISS FFT by Mark Borgerding (BSD-3-Clause), but is
 * specialised to the 512-point real transforms the codec needs and
 * re-implemented with int32 data and compile-time Q31 twiddles so the
 * library contains no floating point arithmetic.  The pack/unpack
 * formulas were verified against the direct DFT.
 */

#include "fft_fixed.h"
#include "fx_mul.h"

#include <string.h>

/* twiddle factor tables for the fixed-point FFT (Q31).
 *  fft_tw:  e^{-j 2 pi k / 256}, k = 0..127   (256-point complex FFT stages)
 *  fft_hw:  e^{-j pi k / 256},  k = 0..127   (real-FFT pack/unpack, N=512)
 *  Generated with double precision; no floating point at runtime. */
const int32_t fft_tw_cos[128] = {
      2147483647,   2146836865,   2144896909,   2141664947,
      2137142926,   2131333571,   2124240379,   2115867625,
      2106220351,   2095304369,   2083126253,   2069693341,
      2055013722,   2039096240,   2021950483,   2003586778,
      1984016188,   1963250500,   1941302224,   1918184580,
      1893911493,   1868497585,   1841958164,   1814309215,
      1785567395,   1755750016,   1724875039,   1692961061,
      1660027308,   1626093615,   1591180425,   1555308767,
      1518500249,   1480777044,   1442161874,   1402677999,
      1362349204,   1321199780,   1279254515,   1236538675,
      1193077990,   1148898640,   1104027236,   1058490807,
      1012316784,    965532978,    918167571,    870249095,
       821806413,    772868706,    723465451,    673626408,
       623381597,    572761285,    521795963,    470516330,
       418953276,    367137860,    315101294,    262874923,
       210490206,    157978697,    105372028,     52701887,
               0,    -52701887,   -105372028,   -157978697,
      -210490206,   -262874923,   -315101294,   -367137860,
      -418953276,   -470516330,   -521795963,   -572761285,
      -623381597,   -673626408,   -723465451,   -772868706,
      -821806413,   -870249095,   -918167571,   -965532978,
     -1012316784,  -1058490807,  -1104027236,  -1148898640,
     -1193077990,  -1236538675,  -1279254515,  -1321199780,
     -1362349204,  -1402677999,  -1442161874,  -1480777044,
     -1518500249,  -1555308767,  -1591180425,  -1626093615,
     -1660027308,  -1692961061,  -1724875039,  -1755750016,
     -1785567395,  -1814309215,  -1841958164,  -1868497585,
     -1893911493,  -1918184580,  -1941302224,  -1963250500,
     -1984016188,  -2003586778,  -2021950483,  -2039096240,
     -2055013722,  -2069693341,  -2083126253,  -2095304369,
     -2106220351,  -2115867625,  -2124240379,  -2131333571,
     -2137142926,  -2141664947,  -2144896909,  -2146836865,
};
const int32_t fft_tw_sin[128] = {
               0,    -52701887,   -105372028,   -157978697,
      -210490206,   -262874923,   -315101294,   -367137860,
      -418953276,   -470516330,   -521795963,   -572761285,
      -623381597,   -673626408,   -723465451,   -772868706,
      -821806413,   -870249095,   -918167571,   -965532978,
     -1012316784,  -1058490807,  -1104027236,  -1148898640,
     -1193077990,  -1236538675,  -1279254515,  -1321199780,
     -1362349204,  -1402677999,  -1442161874,  -1480777044,
     -1518500249,  -1555308767,  -1591180425,  -1626093615,
     -1660027308,  -1692961061,  -1724875039,  -1755750016,
     -1785567395,  -1814309215,  -1841958164,  -1868497585,
     -1893911493,  -1918184580,  -1941302224,  -1963250500,
     -1984016188,  -2003586778,  -2021950483,  -2039096240,
     -2055013722,  -2069693341,  -2083126253,  -2095304369,
     -2106220351,  -2115867625,  -2124240379,  -2131333571,
     -2137142926,  -2141664947,  -2144896909,  -2146836865,
     -2147483647,  -2146836865,  -2144896909,  -2141664947,
     -2137142926,  -2131333571,  -2124240379,  -2115867625,
     -2106220351,  -2095304369,  -2083126253,  -2069693341,
     -2055013722,  -2039096240,  -2021950483,  -2003586778,
     -1984016188,  -1963250500,  -1941302224,  -1918184580,
     -1893911493,  -1868497585,  -1841958164,  -1814309215,
     -1785567395,  -1755750016,  -1724875039,  -1692961061,
     -1660027308,  -1626093615,  -1591180425,  -1555308767,
     -1518500249,  -1480777044,  -1442161874,  -1402677999,
     -1362349204,  -1321199780,  -1279254515,  -1236538675,
     -1193077990,  -1148898640,  -1104027236,  -1058490807,
     -1012316784,   -965532978,   -918167571,   -870249095,
      -821806413,   -772868706,   -723465451,   -673626408,
      -623381597,   -572761285,   -521795963,   -470516330,
      -418953276,   -367137860,   -315101294,   -262874923,
      -210490206,   -157978697,   -105372028,    -52701887,
};
const int32_t fft_hw_cos[128] = {
      2147483647,   2147321945,   2146836865,   2146028479,
      2144896909,   2143442325,   2141664947,   2139565042,
      2137142926,   2134398965,   2131333571,   2127947205,
      2124240379,   2120213650,   2115867625,   2111202958,
      2106220351,   2100920555,   2095304369,   2089372637,
      2083126253,   2076566159,   2069693341,   2062508835,
      2055013722,   2047209132,   2039096240,   2030676268,
      2021950483,   2012920200,   2003586778,   1993951624,
      1984016188,   1973781966,   1963250500,   1952423376,
      1941302224,   1929888719,   1918184580,   1906191569,
      1893911493,   1881346201,   1868497585,   1855367580,
      1841958164,   1828271355,   1814309215,   1800073848,
      1785567395,   1770792043,   1755750016,   1740443580,
      1724875039,   1709046738,   1692961061,   1676620431,
      1660027308,   1643184190,   1626093615,   1608758157,
      1591180425,   1573363067,   1555308767,   1537020243,
      1518500249,   1499751575,   1480777044,   1461579513,
      1442161874,   1422527050,   1402677999,   1382617710,
      1362349204,   1341875532,   1321199780,   1300325059,
      1279254515,   1257991319,   1236538675,   1214899812,
      1193077990,   1171076495,   1148898640,   1126547765,
      1104027236,   1081340445,   1058490807,   1035481765,
      1012316784,    988999351,    965532978,    941921200,
       918167571,    894275670,    870249095,    846091463,
       821806413,    797397602,    772868706,    748223418,
       723465451,    698598533,    673626408,    648552837,
       623381597,    598116478,    572761285,    547319836,
       521795963,    496193509,    470516330,    444768293,
       418953276,    393075166,    367137860,    341145265,
       315101294,    289009871,    262874923,    236700388,
       210490206,    184248325,    157978697,    131685278,
       105372028,     79042909,     52701887,     26352928,
};
const int32_t fft_hw_sin[128] = {
               0,    -26352928,    -52701887,    -79042909,
      -105372028,   -131685278,   -157978697,   -184248325,
      -210490206,   -236700388,   -262874923,   -289009871,
      -315101294,   -341145265,   -367137860,   -393075166,
      -418953276,   -444768293,   -470516330,   -496193509,
      -521795963,   -547319836,   -572761285,   -598116478,
      -623381597,   -648552837,   -673626408,   -698598533,
      -723465451,   -748223418,   -772868706,   -797397602,
      -821806413,   -846091463,   -870249095,   -894275670,
      -918167571,   -941921200,   -965532978,   -988999351,
     -1012316784,  -1035481765,  -1058490807,  -1081340445,
     -1104027236,  -1126547765,  -1148898640,  -1171076495,
     -1193077990,  -1214899812,  -1236538675,  -1257991319,
     -1279254515,  -1300325059,  -1321199780,  -1341875532,
     -1362349204,  -1382617710,  -1402677999,  -1422527050,
     -1442161874,  -1461579513,  -1480777044,  -1499751575,
     -1518500249,  -1537020243,  -1555308767,  -1573363067,
     -1591180425,  -1608758157,  -1626093615,  -1643184190,
     -1660027308,  -1676620431,  -1692961061,  -1709046738,
     -1724875039,  -1740443580,  -1755750016,  -1770792043,
     -1785567395,  -1800073848,  -1814309215,  -1828271355,
     -1841958164,  -1855367580,  -1868497585,  -1881346201,
     -1893911493,  -1906191569,  -1918184580,  -1929888719,
     -1941302224,  -1952423376,  -1963250500,  -1973781966,
     -1984016188,  -1993951624,  -2003586778,  -2012920200,
     -2021950483,  -2030676268,  -2039096240,  -2047209132,
     -2055013722,  -2062508835,  -2069693341,  -2076566159,
     -2083126253,  -2089372637,  -2095304369,  -2100920555,
     -2106220351,  -2111202958,  -2115867625,  -2120213650,
     -2124240379,  -2127947205,  -2131333571,  -2134398965,
     -2137142926,  -2139565042,  -2141664947,  -2143442325,
     -2144896909,  -2146028479,  -2146836865,  -2147321945,
};


/*
  In-place iterative radix-2 DIT complex FFT of FFT_FIXED_N points.
  sign = -1: forward (e^{-j...}), sign = +1: inverse (e^{+j...}).
  Unscaled in both directions; every intermediate value stays within
  sum(|x|) of the input sequence.

  The butterfly is instantiated twice via BUTTERFLY_STAGE(NEG) so the
  twiddle imaginary sign is a compile-time constant: a runtime select
  here cost ~5 instructions + 2 stack round-trips per butterfly (the
  dominant M4 decode cost).  The NEG instantiation must stay in this
  file (not a shared inline) or -Os stops folding it.
*/
/* j = 0 butterflies: the twiddle is exactly e^{-j0} = (2^31-1, 0) in Q31, so
 * the four products collapse.  Note this is NOT the identity: the Q31
 * truncation gives (v*(2^31-1)) >> 31 == v - ceil(v/2^31), i.e. v-1 for
 * v > 0, v+1 for v == INT32_MIN, and v otherwise.  Unscaled FFT stages do
 * reach INT32_MIN, so all three cases are handled here; the guest bench
 * changed BITS3200 until the INT32_MIN case was included.
 * 255 of the 1024 butterflies per 256-point transform take this path, which
 * also skips the twiddle-table fetch (no cache, execute-in-place here). */
static inline int32_t fx_q31_maxmul(int32_t v)
{
    if (v > 0)
        return v - 1;
    if (v == INT32_MIN)
        return v + 1;
    return v;
}

#define BUTTERFLY_UNITY                                                        \
    do {                                                                       \
        for (uint32_t base = 0; base < FFT_FIXED_N; base += len) {             \
            int32_t ar = x[base + half].r;                                     \
            int32_t ai = x[base + half].i;                                     \
            int32_t tr = fx_q31_maxmul(ar);                                    \
            int32_t ti0 = fx_q31_maxmul(ai);                                   \
            int32_t ur = x[base].r;                                            \
            int32_t ui = x[base].i;                                            \
            x[base + half].r = ur - tr;                                        \
            x[base + half].i = ui - ti0;                                       \
            x[base].r = ur + tr;                                               \
            x[base].i = ui + ti0;                                              \
        }                                                                      \
    } while (0)

#define BUTTERFLY_STAGE(NEG)                                                   \
    do {                                                                       \
        for (uint32_t base = 0; base < FFT_FIXED_N; base += len) {             \
            for (uint32_t j = 1; j < half; j++) {                              \
                uint32_t ti = j * tstep;                                       \
                int32_t wr = fft_tw_cos[ti];                                   \
                int32_t wi = NEG ? -fft_tw_sin[ti] : fft_tw_sin[ti];           \
                int32_t ar = x[base + j + half].r;                             \
                int32_t ai = x[base + j + half].i;                             \
                int32_t tr = fx_mpy2_shr(ar, wr, ai, wi, 31);                  \
                int32_t ti_ = fx_mpy2p_shr(ar, wi, ai, wr, 31);                \
                int32_t ur = x[base + j].r;                                    \
                int32_t ui = x[base + j].i;                                    \
                x[base + j + half].r = ur - tr;                                \
                x[base + j + half].i = ui - ti_;                               \
                x[base + j].r = ur + tr;                                       \
                x[base + j].i = ui + ti_;                                      \
            }                                                                  \
        }                                                                      \
    } while (0)

static void fft_complex(cpx_q_t *x, int sign)
{
    /* bit reversal permutation */
    for (uint32_t i = 1, j = 0; i < FFT_FIXED_N; i++) {
        uint32_t bit = FFT_FIXED_N >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            cpx_q_t t = x[i]; x[i] = x[j]; x[j] = t;
        }
    }

    /* butterflies; stage length 2, 4, ..., N */
    for (uint32_t len = 2; len <= FFT_FIXED_N; len <<= 1) {
        uint32_t half = len >> 1;
        uint32_t tstep = FFT_FIXED_N / len; /* twiddle index step */
        BUTTERFLY_UNITY; /* j = 0: twiddle is exactly 1, no products needed */
        if (half == 1)
            continue; /* the len == 2 stage is entirely unity twiddles */
        if (sign > 0)
            BUTTERFLY_STAGE(1);
        else
            BUTTERFLY_STAGE(0);
    }
}

void fft_real_fwd512(const int32_t *time, cpx_q_t *freq, cpx_q_t *scratch)
{
    /* pack even samples in re, odd samples in im; consumes all of
       time in one copy so the whole input is read before any output
       is written below (time may alias freq) */
    memcpy(scratch, time, FFT_FIXED_N * sizeof(cpx_q_t));

    fft_complex(scratch, -1);

    /*
      Unpack to the 512-point real spectrum, bins 0..256:
        X[0]   = Z0.r + Z0.i          (real)
        X[256] = Z0.r - Z0.i          (real)
        X[k]   = A - j*tw*B,  k = 1..255, with
                 A = (Z[k] + conj(Z[256-k])) / 2
                 B = (Z[k] - conj(Z[256-k])) / 2
                 tw = e^{-j pi k / 256}
      Bins 257..511 are the Hermitian partners of 1..255 and are not
      stored; callers mirror them when needed.
    */
    freq[0].r = scratch[0].r + scratch[0].i;
    freq[0].i = 0;
    freq[256].r = scratch[0].r - scratch[0].i;
    freq[256].i = 0;

    for (int k = 1; k <= 255; k++) {
        int32_t zr = scratch[k].r, zi = scratch[k].i;
        int32_t zcr = scratch[256 - k].r, zci = -scratch[256 - k].i;
        int32_t Ar = zr + zcr, Ai = zi + zci;
        int32_t Br = zr - zcr, Bi = zi - zci;
        /* twiddle e^{-j pi k / 256}: direct for k <= 127, and
           -conj(tw[256-k]) for k >= 128 */
        int32_t wr, wi;
        if (k == 128) {
            wr = 0;
            wi = -2147483647; /* e^{-j pi/2} = -j at full Q31 scale */
        } else if (k <= 127) {
            wr = fft_hw_cos[k];
            wi = fft_hw_sin[k];
        } else {
            wr = -fft_hw_cos[256 - k];
            wi = fft_hw_sin[256 - k];
        }
        int32_t cr = fx_mpy2_shr(Br, wr, Bi, wi, 31);
        int32_t ci = fx_mpy2p_shr(Br, wi, Bi, wr, 31);
        /* X[k] = A - j*tw*B with A, B halved: -j*(cr + j*ci) = ci - j*cr */
        freq[k].r = (Ar + ci) >> 1;
        freq[k].i = (Ai - cr) >> 1;
    }
}

void fft_real_inv512(const cpx_q_t *freq, int32_t *time, cpx_q_t *scratch)
{
    /*
      Inverse packing (verified against the direct Hermitian inverse
      DFT).  With X[k+256] = conj(X[256-k]) for k = 1..255 and X[256]
      at Nyquist, the 256-point spectrum of the packed sequence
      g[n] = y[2n] + j*y[2n+1] is

        Zg[k] = G + j * e^{+j 2 pi k / 512} * D

      with G = X[k] + X[k+256] and D = X[k] - X[k+256].  An unscaled
      256-point inverse of Zg yields g directly, so y[2n] = Re g[n]
      and y[2n+1] = Im g[n].
    */
    for (int k = 0; k < FFT_FIXED_N; k++) {
        int32_t xr = freq[k].r, xi = freq[k].i;
        int32_t x2r, x2i;
        if (k == 0) {
            x2r = freq[256].r;
            x2i = freq[256].i;
        } else {
            x2r = freq[256 - k].r;
            x2i = -freq[256 - k].i;
        }
        int32_t Gr = xr + x2r, Gi = xi + x2i;
        int32_t Dr = xr - x2r, Di = xi - x2i;
        /* twiddle e^{+j pi k / 256}: conjugate of the forward table
           entry; for k >= 128 use the k' = 256-k symmetry */
        int32_t wr, wi;
        if (k == 128) {
            wr = 0;
            wi = 2147483647; /* e^{+j pi/2} = +j at full Q31 scale */
        } else if (k <= 127) {
            wr = fft_hw_cos[k];
            wi = -fft_hw_sin[k];
        } else {
            wr = -fft_hw_cos[256 - k];
            wi = -fft_hw_sin[256 - k];
        }
        int32_t cr = fx_mpy2_shr(Dr, wr, Di, wi, 31);
        int32_t ci = fx_mpy2p_shr(Dr, wi, Di, wr, 31);
        /* j * (cr + j*ci) = -ci + j*cr */
        scratch[k].r = Gr - ci;
        scratch[k].i = Gi + cr;
    }

    fft_complex(scratch, +1);

    for (int n = 0; n < FFT_FIXED_N; n++) {
        time[2 * n] = scratch[n].r;
        time[2 * n + 1] = scratch[n].i;
    }
}
