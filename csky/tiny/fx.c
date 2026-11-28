/* Guest-side validation of the fx_mul* sequences on CK803S: candidate
 * (32-bit only) versus the libgcc 64-bit reference, on the target itself.
 * Build: see build_fx.sh; run under qemu-system-cskyv2 -M smartl -cpu ck803s.
 */
#define GUEST 1
#include "../fx_mul_test.c"

static volatile uint32_t *const uart = (volatile uint32_t *)0x40015000;

static void wr(const char *s)
{
    while (*s)
        *uart = (uint32_t)*s++;
}

static void wr_hex(unsigned long v)
{
    static const char d[] = "0123456789abcdef";
    char buf[11];
    int i = 10;
    buf[i] = 0;
    do
        buf[--i] = d[v & 15];
    while (v >>= 4);
    buf[--i] = 'x';
    buf[--i] = '0';
    wr(&buf[i]);
}

int p5_main(void);

int p5_main(void)
{
    static const int32_t edge[] = {
        0, 1, -1, 2, -2, 0x7FFFFFFF, (int32_t)0x80000000, 0x7FFFFFFE,
        (int32_t)0x80000001, 65535, 65536, 65537, -65535, -65536, -65537,
        0x40000000, (int32_t)0xC0000000, 32767, 32768, -32767, -32768,
        0x00FF00FF, (int32_t)0xFF00FF00, 0x55555555, (int32_t)0xAAAAAAAA,
        (int32_t)0xFFFF0000, 0x0000FFFF, 0x7FFF0000, 1 << 30, -(1 << 30)
    };
    const int ne = (int)(sizeof edge / sizeof edge[0]);
    unsigned long bad = 0, n = 0;

    for (int i = 0; i < ne; i++)
        for (int j = 0; j < ne; j++)
            for (unsigned s = 0; s <= 32; s++) {
                n++;
                if (fx_mpy_shr(edge[i], edge[j], s) != REF_SHR(edge[i], edge[j], s))
                    bad++;
                n++;
                if (fx_mpy2_shr(edge[i], edge[j], edge[j], edge[i], s) !=
                    REF_SHR2(edge[i], edge[j], edge[j], edge[i], s))
                    bad++;
            }

    static const int32_t bs[] = { 0x7FFFFFFF, (int32_t)0x80000000, -1, 1 };
    for (unsigned k = 0; k < 4; k++)
        for (int32_t a = -(1 << 18); a < (1 << 18); a++) {
            n++;
            if (fx_mpy_shr(a, bs[k], 31) != REF_SHR(a, bs[k], 31))
                bad++;
            n++;
            if (fx_mpy_shr(a, bs[k], 17) != REF_SHR(a, bs[k], 17))
                bad++;
            n++;
            if (fx_mpy2_shr(a, bs[k], a, bs[3 - k], 31) != REF_SHR2(a, bs[k], a, bs[3 - k], 31))
                bad++;
        }

    for (long i = 0; i < 200000; i++) {
        int32_t a = (int32_t)rnd(), b = (int32_t)rnd();
        int32_t c = (int32_t)rnd(), d = (int32_t)rnd();
        unsigned s = rnd() % 33, s2 = rnd() % 33;
        if ((i & 3) == 0) {
            a = (int32_t)(rnd() & 0xFFFF0000u);
            b = (int32_t)(rnd() & 0x0000FFFFu);
        }
        n++;
        if (fx_mpy_shr(a, b, s) != REF_SHR(a, b, s))
            bad++;
        n++;
        if (fx_mpy2_shr(a, b, c, d, s2) != REF_SHR2(a, b, c, d, s2))
            bad++;
    }

    wr("FXMUL cases=");
    wr_hex(n);
    wr(" bad=");
    wr_hex(bad);
    wr(bad ? " FAIL\n" : " PASS\n");
    asm volatile("bkpt");
    for (;;)
        ;
}
