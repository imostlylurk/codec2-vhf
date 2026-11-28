/* Validate the bench-local libc in csky/cross_build.sh against string.h:
 * same sizes, same alignments, same overlap classes.
 *
 *   sed -n '/^cat > \$OUT\/freelib.c/,/^EOF$/p' csky/cross_build.sh | sed '1d;$d' > /tmp/freelib.c
 *   gcc -O2 -I. /tmp/freelib_chk.c -o /tmp/freelib_chk && /tmp/freelib_chk
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* pull the bench implementations in under private names so libc's remain the
 * reference */
#define memset  fx_memset
#define memcpy  fx_memcpy
#define memmove fx_memmove
#define memcmp  fx_memcmp
#include "/tmp/freelib.c"
#undef memset
#undef memcpy
#undef memmove
#undef memcmp

static uint64_t st = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void)
{
    st ^= st << 13; st ^= st >> 7; st ^= st << 17;
    return (uint32_t)(st >> 32);
}

int main(void)
{
    static unsigned char A[600], B[600], G[600], H[600];
    unsigned long cases = 0, bad = 0;
    for (unsigned long it = 0; it < 200000 && bad <= 4; it++) {
        unsigned n = rnd() % 200;
        unsigned oa = rnd() % 8, ob = rnd() % 8;
        unsigned char val = (unsigned char)rnd();
        for (unsigned i = 0; i < sizeof(A); i++) A[i] = G[i] = (unsigned char)rnd();
        fx_memset(A + oa, val, n);
        memset(G + oa, val, n);
        cases++;
        if (memcmp(A, G, sizeof(A))) { printf("memset MISMATCH n=%u off=%u\n", n, oa); bad++; }

        for (unsigned i = 0; i < sizeof(A); i++) A[i] = G[i] = B[i] = (unsigned char)rnd();
        fx_memcpy(A + oa, B + ob, n);
        memcpy(G + oa, B + ob, n);
        cases++;
        if (memcmp(A, G, sizeof(A))) { printf("memcpy MISMATCH n=%u oa=%u ob=%u\n", n, oa, ob); bad++; }

        for (int dir = 0; dir < 2; dir++) {
            unsigned so, dof;
            if (dir == 0) { so = 10; dof = 10 + rnd() % 20; }
            else          { dof = 10; so = 10 + rnd() % 20; }
            for (unsigned i = 0; i < sizeof(A); i++) A[i] = B[i] = G[i] = H[i] = (unsigned char)rnd();
            fx_memmove(A + dof, A + so, n);
            memmove(G + dof, G + so, n);
            cases++;
            if (memcmp(A, G, sizeof(A))) { printf("memmove MISMATCH n=%u so=%u do=%u\n", n, so, dof); bad++; }
        }
        cases++;
        if (fx_memcmp(A, G, sizeof(A)) != memcmp(A, G, sizeof(A))) { printf("memcmp MISMATCH\n"); bad++; }
    }
    printf("freelib cases=%lu bad=%lu %s\n", cases, bad, bad ? "FAIL" : "PASS");
    return bad != 0;
}
