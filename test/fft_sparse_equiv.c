/*
  Equivalence test for fft_real_fwd512_sparse() against fft_real_fwd512().
  Standalone on purpose - it is a bit-exactness proof for one function, not
  part of the runtime suite:

      gcc -O2 -Wall -Iinc -Isrc test/fft_sparse_equiv.c src/fft_fixed.c -o /tmp/fftsparse
      /tmp/fftsparse

  Add -DC2VHF_FFT_STATS to see whether the pruned stages ever fell back to
  dense.
*/
#include "fft_fixed.h"

#include <stdint.h>
#include <stdio.h>

static uint64_t st = 0xDEADBEEFCAFEBABEull;
static uint32_t rnd(void)
{
    st ^= st << 13;
    st ^= st >> 7;
    st ^= st << 17;
    return (uint32_t)(st >> 32);
}

int main(void)
{
    static int32_t in[512];
    static cpx_q_t dense[512], sparse[512], sd[512], ss[512];
    static const int nz_list[] = { 1, 2, 3, 10, 11, 12, 15, 16, 40, 0 };
    unsigned long cases = 0, bad = 0;

    for (int round = 0; round < 4000; round++) {
        for (int li = 0; nz_list[li] || li == 0; li++) {
            int nz = nz_list[li];
            for (int i = 0; i < 512; i++)
                in[i] = 0;
            /* LPC-coefficient-like magnitudes, with the awkward values mixed in */
            for (int i = 0; i < nz && i < 512; i++) {
                uint32_t r = rnd();
                switch (r & 3) {
                case 0: in[i] = (int32_t)(r & 0x3FFFFFF); break;
                case 1: in[i] = -(int32_t)(r & 0x3FFFFFF); break;
                case 2: in[i] = (int32_t)(r & 0x3FF) - 512; break;
                default: in[i] = (r & 8) ? 0 : (int32_t)((r & 1) ? 0x7FFFFFFF : (uint32_t)0x80000000); break;
                }
            }
            if (nz >= 512) continue;

            fft_real_fwd512(in, dense, sd);
            fft_real_fwd512_sparse(in, sparse, ss, nz);
            cases++;
            for (int k = 0; k <= 256; k++) {
                if (dense[k].r != sparse[k].r || dense[k].i != sparse[k].i) {
                    if (bad < 10)
                        printf("MISMATCH nz=%d k=%d dense=(%d,%d) sparse=(%d,%d)\n", nz, k,
                               dense[k].r, dense[k].i, sparse[k].r, sparse[k].i);
                    bad++;
                    break;
                }
            }
        }
    }
    printf("fft_sparse vs dense: %lu cases, %lu mismatched %s\n", cases, bad, bad ? "FAIL" : "PASS");
    return bad != 0;
}
