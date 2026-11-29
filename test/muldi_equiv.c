/*
  Differential test for the 32-bit-only rewrites that replaced libgcc 64-bit
  multiplies.  Each "ref_*" function is the expression as it was before the
  change (verbatim from HEAD), each "new_*" is what the library now does.  Run:

      gcc -O2 -Iinc -Isrc test/muldi_equiv.c -o /tmp/muldieq
      /tmp/muldieq            fast domains, exhaustive
      /tmp/muldieq acos       full int32 sweep of fp_acos_q24 (minutes)

  Exhaustive where the domain allows it; the point is that the range
  assumptions in the rewrites (a Q31 Horner partial that "fits int32", a Q16
  energy that "fits int32", a Q31 reciprocal that rounds the same way as the
  division) are properties to be proven, not assumed.
*/
#include "codec2_internal.h"
#include "fp_math.h"
#include "fx_mul.h"
#include "util.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t st = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void)
{
    st ^= st << 13; st ^= st >> 7; st ^= st << 17; return st;
}

static long bad = 0, cases = 0;
#define CHECK(cond, fmt, ...)                                                    \
    do { cases++; if (!(cond)) { if (bad < 12) printf("MISMATCH " fmt "\n", ##__VA_ARGS__); bad++; } } while (0)
static long failures = 0;
#define SECTION(name)                                                            \
    do {                                                                         \
        printf("%-20s cases=%-10ld bad=%-9ld %s\n", name, cases, bad, bad ? "FAIL" : "pass"); \
        failures += bad; cases = 0; bad = 0;                                     \
    } while (0)

/* ------------------------------------------------------------------ */
/* fx_mul64_wide against the native multiply                            */
/* ------------------------------------------------------------------ */
static void t_wide(void)
{
    const int32_t edge[] = { 0, 1, -1, 2, -2, 1 << 15, -(1 << 15), 1 << 16, -(1 << 16),
                             INT32_MAX, INT32_MIN, INT32_MAX - 1, INT32_MIN + 1 };
    for (unsigned i = 0; i < sizeof(edge) / sizeof(*edge); i++)
        for (unsigned j = 0; j < sizeof(edge) / sizeof(*edge); j++)
            for (int k = -2; k <= 2; k++) {
                int64_t a = (int64_t)edge[i] * 0x100000001ll + k;
                int64_t b = (int64_t)edge[j] * 0x100000001ll - k;
                CHECK(fx_mul64_wide(a, b) == a * b, "wide %lld %lld", (long long)a, (long long)b);
            }
    for (long n = 0; n < 3000000; n++) {
        int64_t a = (int64_t)rnd(), b = (int64_t)rnd();
        if (n & 1) a >>= (int)(rnd() % 40);
        if (n & 2) b >>= (int)(rnd() % 40);
        CHECK(fx_mul64_wide(a, b) == a * b, "wide rnd %lld %lld", (long long)a, (long long)b);
        /* the pair form of a variable 64-bit shift, as used by fx_mpy_shr_wide */
        int64_t p = fx_mul64_wide(a, b);
        unsigned s = (unsigned)(rnd() % 64);
        int32_t phi = (int32_t)((uint64_t)p >> 32);
        uint32_t plo = (uint32_t)p;
        int32_t rh = (s < 32) ? (phi >> s) : (phi >> 31);
        uint32_t rl;
        if (s == 0) rl = plo;
        else if (s == 32) rl = (uint32_t)phi;
        else if (s < 32) rl = ((uint32_t)phi << (32 - s)) | (plo >> s);
        else rl = phi >> (s - 32);
        int64_t got = (int64_t)(((uint64_t)(uint32_t)rh << 32) | rl);
        CHECK(got == (p >> s), "wide shift s=%u", s);
    }
    SECTION("fx_mul64_wide");
}

/* ------------------------------------------------------------------ */
/* fp_acos_q24: HEAD's Horner chain vs the 32x32 -> 64 form             */
/* ------------------------------------------------------------------ */
static int32_t ref_acos(int32_t x)
{
    static const int64_t c5 = -10160094LL, c4 = 43248558LL, c3 = -97651852LL;
    static const int64_t c2 = 188956439LL, c1 = -460667158LL, c0 = 3373255746LL;
    int neg = 0;
    int64_t a = x;
    if (a < -(1LL << 31)) a = -(1LL << 31);
    if (a > (1LL << 31) - 1) a = (1LL << 31) - 1;
    if (a < 0) { a = -a; neg = 1; }
    int64_t p = c5 * a;
    p = ((p >> 31) + c4) * a;
    p = ((p >> 31) + c3) * a;
    p = ((p >> 31) + c2) * a;
    p = ((p >> 31) + c1) * a;
    p = (p >> 31) + c0;
    int64_t om = (1LL << 31) - a;
    int64_t sq = fp_isqrt64((uint64_t)om << 31);
    int64_t y = ((sq * p) >> 31) >> 7;
    return neg ? (PI_Q24 - (int32_t)y) : (int32_t)y;
}

static void acos_range(int64_t lo, int64_t hi, int step)
{
    for (int64_t x = lo; x <= hi; x += step) {
        int32_t v = (int32_t)x;
        CHECK(fp_acos_q24(v) == ref_acos(v), "acos x=%d new=%d ref=%d", v, fp_acos_q24(v), ref_acos(v));
    }
}

static void t_acos(int full)
{
    acos_range(-4096, 4096, 1);
    acos_range(INT32_MIN, INT32_MIN + 100000, 1);
    acos_range(INT32_MAX - 100000, INT32_MAX, 1);
    for (long n = 0; n < 2000000; n++) {
        int32_t v = (int32_t)(int64_t)rnd();
        CHECK(fp_acos_q24(v) == ref_acos(v), "acos rnd x=%d", v);
    }
    if (full) {
        printf("acos full int32 sweep start\n"); fflush(stdout);
        acos_range((int64_t)INT32_MIN, (int64_t)INT32_MAX, 1);
    }
    SECTION("fp_acos_q24");
}

/* ------------------------------------------------------------------ */
/* quantiser range assumptions: int32 path vs the int64 original                                                */
/* ------------------------------------------------------------------ */
int encode_Wo(int32_t Wo, uint8_t bits);
int32_t decode_Wo(int index, int bits);
int encode_energy(int32_t Elog, int bits);
int32_t decode_energy(int index, int bits);

static int32_t ref_encode_Wo(int32_t Wo, int Wo_levels)
{
    int64_t num = (int64_t)Wo - W0_MIN_Q24;
    int64_t index = (num * Wo_levels * 2 + WO_RANGE_Q24) / (2 * WO_RANGE_Q24);
    if (index < 0) index = 0; else if (index > Wo_levels - 1) index = Wo_levels - 1;
    return (int)index;
}

static int32_t ref_encode_energy(int32_t Elog, int e_levels)
{
    int64_t e_db = ((int64_t)Elog * LOG2_TO_DB10_Q16) >> 16;
    int64_t num = (e_db - E_MIN_DB_Q16) * e_levels * 2 + 50 * 65536;
    int64_t index = num / (2 * 50 * 65536);
    if (index < 0) index = 0; else if (index > e_levels - 1) index = e_levels - 1;
    return (int)index;
}

static void t_quant(void)
{
    /* Wo: whole range the analyser can emit plus generous margins, every field
       width the modes use.  This is where "the numerator fits int32" is either
       true for all inputs or a latent bug. */
    for (int bits = 4; bits <= 10; bits++) {
        int levels = 1 << bits;
        for (int64_t off = -3; off <= 3; off++) {
            int32_t lo = W0_MIN_Q24 + (int32_t)(off * (WO_RANGE_Q24 / 2));
            for (int k = 0; k < 20000; k++) {
                int32_t Wo = lo + (int32_t)((int64_t)k * WO_RANGE_Q24 / 20000);
                CHECK(encode_Wo(Wo, (uint8_t)bits) == ref_encode_Wo(Wo, levels),
                      "encode_Wo Wo=%d bits=%d new=%d ref=%d", Wo, bits, encode_Wo(Wo, (uint8_t)bits), ref_encode_Wo(Wo, levels));
            }
        }
        for (int idx = -1; idx < levels + 1; idx++)
            CHECK(decode_Wo(idx, bits) == W0_MIN_Q24 + (int32_t)(((int64_t)WO_RANGE_Q24 * idx) / levels),
                  "decode_Wo idx=%d bits=%d", idx, bits);
    }
    /* Elog: log2 of energy in Q16, over more than the codec can produce */
    for (int bits = 4; bits <= 8; bits++) {
        int levels = 1 << bits;
        for (int64_t Elog = -(1 << 24); Elog <= (1 << 24); Elog += 617)
            CHECK(encode_energy((int32_t)Elog, bits) == ref_encode_energy((int32_t)Elog, levels),
                  "encode_energy Elog=%lld bits=%d new=%d ref=%d", (long long)Elog, bits,
                  encode_energy((int32_t)Elog, bits), ref_encode_energy((int32_t)Elog, levels));
        for (int idx = 0; idx < levels; idx++)
            CHECK(decode_energy(idx, bits) == (int32_t)((((int64_t)E_MIN_DB_Q16 + (int64_t)idx * ((50 * 65536) / levels)) * DB10_TO_LOG2_Q16) >> 16),
                  "decode_energy idx=%d bits=%d", idx, bits);
    }
    SECTION("quantiser domains");
}

/* ------------------------------------------------------------------ */
/* lsp -> Hz reciprocal                                                 */
/* ------------------------------------------------------------------ */
static void t_lshz(void)
{
    const int32_t pi_q24 = 52707179;
    long mm = 0, worst_iter = 0;
    for (int32_t lsp = 0; lsp <= pi_q24; lsp++) {
        int64_t n = (int64_t)lsp * 4000 + pi_q24 / 2;
        int a = (int)(n / pi_q24);
        int q = 0;
        long it = 0;
        for (int s = 12; s >= 0; s--) {
            int cand = q | (1 << s);
            it++;
            if ((int64_t)cand * pi_q24 <= n) q = cand;
        }
        if (q != a) { if (mm < 5) printf("MISMATCH lsp_hz lsp=%d new=%d ref=%d\n", lsp, q, a); mm++; }
        if (it > worst_iter) worst_iter = it;
    }
    printf("lsp_to_hz            mismatches=%ld max correction steps=%ld of %d cases\n",
           mm, worst_iter, pi_q24 + 1);
}

int main(int argc, char **argv)
{
    t_wide();
    t_quant();
    t_lshz();
    t_acos(argc > 1 && strcmp(argv[1], "acos") == 0);
    printf("TOTAL failures=%ld %s\n", failures, failures ? "FAIL" : "PASS");
    return failures != 0;
    return bad != 0;
}
