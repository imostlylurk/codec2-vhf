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

/* Twiddle factor tables for the fixed-point FFT, Q15 in int16_t.
 *  fft_tw:  e^{-j 2 pi k / 256}, k = 0..127   (256-point complex FFT stages)
 *  fft_hw:  e^{-j pi k / 256},  k = 0..127   (real-FFT pack/unpack, N=512)
 *  Generated with double precision; no floating point at runtime.
 *
 *  Q15 rather than Q31 is a CK803S decision.  A Q31 twiddle forces a general
 *  32x32 -> 64 multiply, which this core has no instruction for: the half-split
 *  in fx_mul.h needs four `mult` plus carry logic per product.  A 16-bit
 *  magnitude factor allows fx_mpy16_shr(), two `mult` per product, and it halves
 *  the size of these tables (XIP flash traffic).  Measured on CK803S: encode
 *  -19.6 %, decode -27.6 % on top of the rest, cumulative -34.7 % / -44.9 %
 *  against the pre-optimisation tree.
 *
 *  The cost is twiddle quantisation of 2^-15 relative, so this is NOT
 *  bit-compatible with the Q31 build (about 8 % of frames get a different
 *  quantiser decision).  Audited with tools/acc_audit.py at 3200 bit/s: log
 *  spectral distance 0.1-0.9 dB worse than the Q31 build, still clearly better
 *  than upstream Codec2 1.2 (hts1a 4.12 dB vs 6.71 dB at a -20 dB floor);
 *  aligned segmental SNR -0.79 dB on hts1a and +0.18 dB on LibriVox; output
 *  level 0.2-0.6 dB hot, which is inside the 1.5625 dB energy quantiser step.
 *  Reverting is a single commit: these tables plus the four product sites. */
const int16_t fft_tw_cos[128] = {
    32767, 32758, 32729, 32679, 32610, 32522, 32413, 32286,
    32138, 31972, 31786, 31581, 31357, 31114, 30853, 30572,
    30274, 29957, 29622, 29269, 28899, 28511, 28106, 27684,
    27246, 26791, 26320, 25833, 25330, 24812, 24279, 23732,
    23170, 22595, 22006, 21403, 20788, 20160, 19520, 18868,
    18205, 17531, 16846, 16151, 15447, 14733, 14010, 13279,
    12540, 11793, 11039, 10279,  9512,  8740,  7962,  7180,
     6393,  5602,  4808,  4011,  3212,  2411,  1608,   804,
        0,  -804, -1608, -2411, -3212, -4011, -4808, -5602,
    -6393, -7180, -7962, -8740, -9512, -10279, -11039, -11793,
    -12540, -13279, -14010, -14733, -15447, -16151, -16846, -17531,
    -18205, -18868, -19520, -20160, -20788, -21403, -22006, -22595,
    -23170, -23732, -24279, -24812, -25330, -25833, -26320, -26791,
    -27246, -27684, -28106, -28511, -28899, -29269, -29622, -29957,
    -30274, -30572, -30853, -31114, -31357, -31581, -31786, -31972,
    -32138, -32286, -32413, -32522, -32610, -32679, -32729, -32758,
};
const int16_t fft_tw_sin[128] = {
        0,  -804, -1608, -2411, -3212, -4011, -4808, -5602,
    -6393, -7180, -7962, -8740, -9512, -10279, -11039, -11793,
    -12540, -13279, -14010, -14733, -15447, -16151, -16846, -17531,
    -18205, -18868, -19520, -20160, -20788, -21403, -22006, -22595,
    -23170, -23732, -24279, -24812, -25330, -25833, -26320, -26791,
    -27246, -27684, -28106, -28511, -28899, -29269, -29622, -29957,
    -30274, -30572, -30853, -31114, -31357, -31581, -31786, -31972,
    -32138, -32286, -32413, -32522, -32610, -32679, -32729, -32758,
    -32767, -32758, -32729, -32679, -32610, -32522, -32413, -32286,
    -32138, -31972, -31786, -31581, -31357, -31114, -30853, -30572,
    -30274, -29957, -29622, -29269, -28899, -28511, -28106, -27684,
    -27246, -26791, -26320, -25833, -25330, -24812, -24279, -23732,
    -23170, -22595, -22006, -21403, -20788, -20160, -19520, -18868,
    -18205, -17531, -16846, -16151, -15447, -14733, -14010, -13279,
    -12540, -11793, -11039, -10279, -9512, -8740, -7962, -7180,
    -6393, -5602, -4808, -4011, -3212, -2411, -1608,  -804,
};
const int16_t fft_hw_cos[128] = {
    32767, 32766, 32758, 32746, 32729, 32706, 32679, 32647,
    32610, 32568, 32522, 32470, 32413, 32352, 32286, 32214,
    32138, 32058, 31972, 31881, 31786, 31686, 31581, 31471,
    31357, 31238, 31114, 30986, 30853, 30715, 30572, 30425,
    30274, 30118, 29957, 29792, 29622, 29448, 29269, 29086,
    28899, 28707, 28511, 28311, 28106, 27897, 27684, 27467,
    27246, 27020, 26791, 26557, 26320, 26078, 25833, 25583,
    25330, 25073, 24812, 24548, 24279, 24008, 23732, 23453,
    23170, 22884, 22595, 22302, 22006, 21706, 21403, 21097,
    20788, 20475, 20160, 19841, 19520, 19195, 18868, 18538,
    18205, 17869, 17531, 17190, 16846, 16500, 16151, 15800,
    15447, 15091, 14733, 14373, 14010, 13646, 13279, 12910,
    12540, 12167, 11793, 11417, 11039, 10660, 10279,  9896,
     9512,  9127,  8740,  8351,  7962,  7571,  7180,  6787,
     6393,  5998,  5602,  5205,  4808,  4410,  4011,  3612,
     3212,  2811,  2411,  2009,  1608,  1206,   804,   402,
};
const int16_t fft_hw_sin[128] = {
        0,  -402,  -804, -1206, -1608, -2009, -2411, -2811,
    -3212, -3612, -4011, -4410, -4808, -5205, -5602, -5998,
    -6393, -6787, -7180, -7571, -7962, -8351, -8740, -9127,
    -9512, -9896, -10279, -10660, -11039, -11417, -11793, -12167,
    -12540, -12910, -13279, -13646, -14010, -14373, -14733, -15091,
    -15447, -15800, -16151, -16500, -16846, -17190, -17531, -17869,
    -18205, -18538, -18868, -19195, -19520, -19841, -20160, -20475,
    -20788, -21097, -21403, -21706, -22006, -22302, -22595, -22884,
    -23170, -23453, -23732, -24008, -24279, -24548, -24812, -25073,
    -25330, -25583, -25833, -26078, -26320, -26557, -26791, -27020,
    -27246, -27467, -27684, -27897, -28106, -28311, -28511, -28707,
    -28899, -29086, -29269, -29448, -29622, -29792, -29957, -30118,
    -30274, -30425, -30572, -30715, -30853, -30986, -31114, -31238,
    -31357, -31471, -31581, -31686, -31786, -31881, -31972, -32058,
    -32138, -32214, -32286, -32352, -32413, -32470, -32522, -32568,
    -32610, -32647, -32679, -32706, -32729, -32746, -32758, -32766,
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
/* j = 0 butterflies: the twiddle is exactly e^{-j0} = (1, 0), so the products
 * collapse to a copy.  (Under the old Q31 tables this was NOT the identity --
 * (v*(2^31-1)) >> 31 == v - ceil(v/2^31), and unscaled stages do reach
 * INT32_MIN -- which is worth remembering if these tables ever go back to
 * Q31.)  255 of the 1024 butterflies per 256-point transform take this path,
 * plus the whole first stage, and none of them touches the twiddle table --
 * which matters on a core with no cache running execute-in-place. */
static inline int32_t fx_tw_unity(int32_t v)
{
    return v;
}

#define BUTTERFLY_UNITY                                                        \
    do {                                                                       \
        for (uint32_t base = 0; base < FFT_FIXED_N; base += len) {             \
            int32_t ar = x[base + half].r;                                     \
            int32_t ai = x[base + half].i;                                     \
            int32_t tr = fx_tw_unity(ar);                                    \
            int32_t ti0 = fx_tw_unity(ai);                                   \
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
                int32_t tr = fx_mpy16_shr(ar, wr, 15) - fx_mpy16_shr(ai, wi, 15); \
                int32_t ti_ = fx_mpy16_shr(ar, wi, 15) + fx_mpy16_shr(ai, wr, 15); \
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

/* Unpack a 256-point packed spectrum Z to the 512-point real spectrum.
   Shared by fft_real_fwd512() and fft_real_fwd512_sparse() so the two cannot
   drift apart - the transform is only bit-exact if this half is identical.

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
static void unpack_real_512(const cpx_q_t *scratch, cpx_q_t *freq)
{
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
        int32_t cr = fx_mpy16_shr(Br, wr, 15) - fx_mpy16_shr(Bi, wi, 15);
        int32_t ci = fx_mpy16_shr(Br, wi, 15) + fx_mpy16_shr(Bi, wr, 15);
        /* X[k] = A - j*tw*B with A, B halved: -j*(cr + j*ci) = ci - j*cr */
        freq[k].r = (Ar + ci) >> 1;
        freq[k].i = (Ai - cr) >> 1;
    }
}

void fft_real_fwd512(const int32_t *time, cpx_q_t *freq, cpx_q_t *scratch)
{
    /* pack even samples in re, odd samples in im; consumes all of
       time in one copy so the whole input is read before any output
       is written below (time may alias freq) */
    memcpy(scratch, time, FFT_FIXED_N * sizeof(cpx_q_t));

    fft_complex(scratch, -1);

    unpack_real_512(scratch, freq);
}

/* Bit reversal of a packed index for FFT_FIXED_N = 256. */
static uint32_t fx_br8(uint32_t i)
{
    uint32_t r = 0;
    for (int k = 0; k < 8; k++)
        r = (r << 1) | ((i >> k) & 1u);
    return r;
}

#ifdef C2VHF_FFT_STATS
/* Counts how often the pruned stages had to fall back to dense, so the
 * structural assumption below is measurable.  Host-only build flag. */
#include <stdio.h>
static unsigned long fft_prune_fallbacks;
__attribute__((destructor)) static void fft_stats_dump(void)
{
    fprintf(stderr, "fft sparse fallbacks to dense: %lu\n", fft_prune_fallbacks);
}
#define FFT_STATS_FALLBACK() (fft_prune_fallbacks++)
#else
#define FFT_STATS_FALLBACK() ((void)0)
#endif

/*
  Forward transform of a real sequence whose first nz of FFT_FIXED_N*2
  samples may be non-zero and the rest are zero: an LPC polynomial padded to
  512 points, where nz = LPC_ORD + 1 = 11.

  Bit-exact against fft_real_fwd512() on the same input, by two observations:

    - a butterfly with both inputs zero writes two zeros, and this buffer only
      reaches that state from the explicit zeroing below, so skipping it leaves
      exactly the same values behind;
    - a butterfly whose *twiddled* input is zero needs no products at all: the
      output pair is (u, u).

  Which butterflies are live travels as a sorted run list rather than being
  tested per butterfly: on CK803S a test costs about as much as the cheapest
  butterfly, so a test-driven prune gives back what it saves.  The live slots
  start at the bit-reversals of 0..(nz+1)/2-1 - for 11 taps that is 0, 128,
  64, 192, 32 and 160 - and every run doubles per stage, so the live set stays
  a union of whole half-blocks whose low half is live.  For 11 taps that leaves
  454 of the 1024 butterflies per transform dead and 250 more taking the
  no-product path; the last two of eight stages run dense, once half the buffer
  is live.

  The case the pruned loop does not implement is a live high half whose low
  counterpart is dead, which would need the product with u = 0.  It cannot
  happen for this input family, but it is checked before the stage writes
  anything and the rest of the transform then runs dense, so a different nz
  costs speed rather than correctness.

  Costs 260 bytes of stack for the liveness map.  npack > 8 (nz > 15) is not
  worth pruning and takes the dense path.
*/
void fft_real_fwd512_sparse(const int32_t *time, cpx_q_t *freq, cpx_q_t *scratch, int nz)
{
    int npack = (nz + 1) >> 1;
    if (npack < 1 || npack > 8) {
        fft_real_fwd512(time, freq, scratch);
        return;
    }

    cpx_q_t *x = scratch;
    memset(x, 0, FFT_FIXED_N * sizeof(*x));
    uint8_t live[FFT_FIXED_N];
    memset(live, 0, sizeof(live));

    int32_t pos[8];
    int npos = 0;
    for (int m = 0; m < npack; m++) {
        uint32_t p = fx_br8((uint32_t)m);
        x[p].r = time[2 * m];
        x[p].i = time[2 * m + 1];
        live[p] = 1;
        int k = npos++;
        while (k > 0 && pos[k - 1] > (int32_t)p) {
            pos[k] = pos[k - 1];
            k--;
        }
        pos[k] = (int32_t)p;
    }

    int32_t rs[9], re[9];
    int nrun = 0;
    int nlive = 0;
    for (int k = 0; k < npos; k++) {
        if (nrun && pos[k] == re[nrun - 1])
            re[nrun - 1] = pos[k] + 1;
        else {
            rs[nrun] = pos[k];
            re[nrun] = pos[k] + 1;
            nrun++;
        }
        nlive++;
    }

    int dense = 0;
    for (uint32_t len = 2; len <= FFT_FIXED_N; len <<= 1) {
        uint32_t half = len >> 1;
        uint32_t tstep = FFT_FIXED_N / len;

        /* Density, not span: the live slots of a short polynomial start at
           bit-reversed positions, so they are scattered across the whole
           buffer while still being only a handful of them.  Measuring the
           span instead gives up on pruning at the first stage. */
        if (dense || nlive >= FFT_FIXED_N / 2) {
            dense = 1;
            BUTTERFLY_UNITY;
            if (half == 1)
                continue;
            BUTTERFLY_STAGE(0);
            continue;
        }

        /* a live high half over a dead low half needs products this loop does
           not carry; decided before anything is written */
        int orphan = 0;
        for (int r = 0; r < nrun && !orphan; r++)
            for (int w = rs[r]; w < re[r]; w++)
                if ((w & (int)(len - 1)) >= (int)half && !live[w - (int)half]) {
                    orphan = 1;
                    break;
                }
        if (orphan) {
            FFT_STATS_FALLBACK();
            dense = 1;
            BUTTERFLY_UNITY;
            if (half == 1)
                continue;
            BUTTERFLY_STAGE(0);
            continue;
        }

        for (int r = 0; r < nrun; r++) {
            int s = rs[r], e = re[r];
            for (int base = s & -(int)len; base < e; base += (int)len) {
                int lo = (s > base) ? s : base;
                int hi = (e < base + (int)half) ? e : base + (int)half;
                for (int u = lo; u < hi; u++) {
                    int v = u + (int)half;
                    int32_t ur = x[u].r, ui = x[u].i;
                    if (!live[v]) {
                        /* twiddled input is zero: the pair is (u, u) */
                        x[v].r = ur;
                        x[v].i = ui;
                        live[v] = 1;
                        continue;
                    }
                    int32_t ar = x[v].r, ai = x[v].i;
                    int32_t tr, tii;
                    if (u == base) {
                        tr = ar;
                        tii = ai;
                    } else {
                        uint32_t tix = (uint32_t)(u - base) * tstep;
                        int32_t wr = fft_tw_cos[tix];
                        int32_t wi = -fft_tw_sin[tix];
                        tr = fx_mpy16_shr(ar, wr, 15) - fx_mpy16_shr(ai, wi, 15);
                        tii = fx_mpy16_shr(ar, wi, 15) + fx_mpy16_shr(ai, wr, 15);
                    }
                    x[v].r = ur - tr;
                    x[v].i = ui - tii;
                    x[u].r = ur + tr;
                    x[u].i = ui + tii;
                }
            }
        }

        /* Each run grows by half to cover the partners it just wrote.  The
           bound is deliberately conservative: an over-live slot only causes a
           butterfly that writes zeros, never a wrong value. */
        for (int r = 0; r < nrun; r++)
            re[r] += (int)half;
        int w = 0;
        for (int r = 1; r < nrun; r++) {
            if (rs[r] <= re[w]) {
                if (re[r] > re[w])
                    re[w] = re[r];
            } else {
                w++;
                rs[w] = rs[r];
                re[w] = re[r];
            }
        }
        nrun = w + 1;
        nlive = 0;
        for (int r = 0; r < nrun; r++)
            nlive += re[r] - rs[r];
    }

    unpack_real_512(x, freq);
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
        int32_t cr = fx_mpy16_shr(Dr, wr, 15) - fx_mpy16_shr(Di, wi, 15);
        int32_t ci = fx_mpy16_shr(Dr, wi, 15) + fx_mpy16_shr(Di, wr, 15);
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
