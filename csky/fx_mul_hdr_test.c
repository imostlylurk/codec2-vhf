/* Host validation of inc/fx_mul.h against exact int64 semantics. */
#include "fx_mul.h"
#include <stdio.h>
#include <stdlib.h>

static uint32_t rs = 0xC0FFEE11u;
static uint32_t rnd(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

static long bad = 0, n = 0;

static void one(int32_t a, int32_t b, int32_t c, int32_t d, unsigned s, unsigned s2)
{
    n++;
    if (fx_mpy_q31(a, b) != (int32_t)(((int64_t)a * b) >> 31)) bad++;
    n++;
    if (fx_mpy_shr(a, b, s) != (int32_t)(((int64_t)a * b) >> s)) bad++;
    n++;
    if (fx_mpy2_shr(a, b, c, d, s) != (int32_t)((((int64_t)a * b) - ((int64_t)c * d)) >> s)) bad++;
    n++;
    if (fx_mpy2p_shr(a, b, c, d, s) != (int32_t)((((int64_t)a * b) + ((int64_t)c * d)) >> s)) bad++;
    /* the same three at wide shift counts: variable shifts in the codec reach
     * 48 (NLP block floating point), which is what a 0..32-only test misses */
    n++;
    if (fx_mpy_shr(a, b, s2) != (int32_t)(((int64_t)a * b) >> s2)) bad++;
    n++;
    if (fx_mpy2_shr(a, b, c, d, s2) != (int32_t)((((int64_t)a * b) - ((int64_t)c * d)) >> s2)) bad++;
    n++;
    if (fx_mpy2p_shr(a, b, c, d, s2) != (int32_t)((((int64_t)a * b) + ((int64_t)c * d)) >> s2)) bad++;
    /* 16-bit-factor fast path: |c| <= 32768, s <= 16 */
    if ((c >= -32768) && (c <= 32768)) {
        n++;
        if (fx_mpy16_shr(a, c, s & 15u) != (int32_t)(uint32_t)((uint64_t)((int64_t)a * c) >> (s & 15u))) bad++;
    }

    /* accumulate 12 products, then shift */
    fx_acc acc;
    fx_acc_zero(&acc);
    int64_t ref = 0;
    for (int k = 0; k < 12; k++) {
        int32_t x = (rnd() & 1) ? a : (int32_t)rnd();
        int32_t y = (rnd() & 1) ? b : (int32_t)rnd();
        fx_acc_addmul(&acc, x, y);
        ref += (int64_t)x * y;
    }
    n++;
    if (fx_acc_shr(&acc, s2) != (int32_t)(ref >> s2)) bad++;
    n++;
    if (fx_acc_shr(&acc, 0) != (int32_t)ref) bad++;
    n++;
    if (fx_acc_shr(&acc, 63) != (int32_t)(ref >> 63)) bad++;
}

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
    for (int i = 0; i < ne; i++)
        for (int j = 0; j < ne; j++)
            for (unsigned s = 0; s <= 63; s++)
                for (unsigned s2 = 0; s2 <= 63; s2 += 3)
                    one(edge[i], edge[j], edge[(i + 3) % ne], edge[(j + 5) % ne], s, s2);
    for (long i = 0; i < 3000000; i++) {
        int32_t a = (int32_t)rnd(), b = (int32_t)rnd(), c = (int32_t)rnd(), d = (int32_t)rnd();
        if ((i & 3) == 0) {
            a = (int32_t)(rnd() & 0xFFFF0000u);
            b = (int32_t)(rnd() & 0x0000FFFFu);
        }
        one(a, b, c, d, rnd() % 33, rnd() % 64);
    }
    printf("fx_mul.h: %ld cases, %ld mismatches\n", n, bad);
    return bad != 0;
}
