1|# codec2-vhf fixed-point on HR_C7000's CK803S — measured results
2|
3|Rig: awkaplan/csky-qemu overlay on QEMU 11.1.50-dev, `-M smartl -cpu ck803s`,
4|`-Os -msoft-float -mno-high-registers` cross build, icount plugin at `marker()`.
5|Bit-exactness: all six CSKY checksums equal the host build (run.txt, 2026-11-25).
6|
7|## Per-frame cost (guest instructions, 150/75/75 frames per phase)
8|
9|| task | p50 | p95 | max | __muldi3/f | div64/f | shifts/f |
10||---|---|---|---|---|---|---|
11|| enc 3200 | 2,152,090 | 2,296,107 | 2,393,015 | 35,605 | 118 | 1,686 |
12|| dec 3200 | 2,442,922 | 2,533,405 | 2,562,828 | 37,544 | 211 | 2,504 |
13|| enc 1600 | 4,294,519 | 4,508,574 | 4,659,394 | 71,199 | 227 | 3,372 |
14|| dec 1600 | 4,884,460 | 5,048,627 | 5,050,327 | 75,147 | 413 | 4,955 |
15|| enc 1300 | 3,927,689 | 4,134,465 | 4,298,723 | 65,199 | 215 | 1,923 |
16|| dec 1300 | 4,906,931 | 5,099,119 | 5,126,278 | 75,354 | 439 | 4,981 |
17|
18|## Key findings
19|
20|1. **The fixed-point port costs 4.7× the M4 fixed-point instruction count**
21|   (enc3200 2.16M vs README 457K). Cause is exact, not diffuse: 35.6K
22|   `__muldi3` calls/frame × ~48 insn (4× `mult` Karatsuba + call/push/pop)
23|   ≈ 1.7M insn — the entire gap. CK803S hw mul is 32×32→32; there is no
24|   UMULL equivalent, so every Q31 `(int64_t)a*b >> 31` becomes a libgcc call.
25|2. **Real-time is borderline-feasible at the chip's 168/192 MHz core clock.**
26|   Budget: 3.36M (168 MHz) / 3.84M (192 MHz) cycles per 20 ms frame; double
27|   for the 40 ms modes.
28|
29|   | task | insns | 168 MHz CPI1.0 | 168 MHz CPI1.5 | 192 MHz CPI1.0 | 192 MHz CPI1.5 |
30|   |---|---|---|---|---|---|
31|   | enc 3200 | 2.15M | 64% | 96% | 56% | 84% |
32|   | dec 3200 | 2.44M | 73% | 109% | 64% | 95% |
33|   | enc 1600 | 4.29M | 64% | 96% | 56% | 84% |
34|   | dec 1600 | 4.88M | 73% | 109% | 64% | 95% |
35|   | enc 1300 | 3.93M | 58% | 88% | 51% | 77% |
36|   | dec 1300 | 4.91M | 73% | 110% | 64% | 96% |
37|
38|   Encode fits at 192 MHz with CPI up to ~1.8; decode at 168 MHz needs
39|   CPI < ~1.37 (100% at 109% only if CPI=1.5). CK803S has no caches and
40|   .rodata is XIP from SPI flash, so real CPI is the whole ballgame —
41|   table-in-RAM and fewer libgcc calls buy margin twice (fewer insns AND
42|   fewer flash waits).
43|3. Fix priority if this port is pursued (each also cuts CPI):
44|   a. Inline the Q31 products (extended asm, hi-word-only 3×mult+fixups,
45|      or operands narrowed so a single `mult` suffices where bounds allow)
46|      — removes ~35-75K libgcc calls/frame, ~1.7M insns on 3200 encode.
47|   b. Copy hot twiddle/fraction tables to RAM at init (XIP reads, no cache).
48|   c. `__ash{lr}di3` calls (1.7K-5K/frame): inline shift pairs via asm.
49|   d. 64-bit divides (118-439/frame × ~60 cyc): reciprocal tables, esp. the
50|      `(TWO_PI_Q24<<8)/p` per-pitch-candidate divide in hs_pitch_refinement.
51|   e. No CLZ on CK803S: `fp_log2_q16` → `fp_msb64` → `__clzdi2` per call
52|      (512/frame in aks_to_mag2): nibble-table CLZ.
53|   With (a)+(b), decode likely fits 192 MHz with real margin; 168 MHz is
54|   tight for decode, comfortable for encode.
55|
56|## Reproduce
57|
58|    bash csky/cross_build.sh && CPU=ck803s bash csky/run_csky.sh
59|    python3 csky/parse_csky4.py csky/out/run.txt   # see note below
60|
61|Crt0 caveat: SP is r14. `lrw r15, __stack_top` silently corrupts everything
62|(see csky/crt0.S). `-singlestep` gone in QEMU 11 (`-accel tcg,one-insn-per-tb=on`);
63|read serial via `-serial file:`, pipes lose it on kill.
64|
65|## Accuracy audit (fixed-point encode vs upstream float Codec2 1.2)
66|
67|Reference = /usr/bin/c2enc + /usr/bin/c2dec (Codec2 1.2).  Segmental SNR
68|(160-sample segs, hop 80, silence-gated at 2e6, voiced segs only), input
69|speech as reference:
70|
71| mode  file        float ref   fixed port   delta
72| 3200  hts1a          -2.37       -2.07     +0.30
73| 3200  librivox       -3.18       -3.13     +0.05
74| 1600  hts1a          -2.31       -1.94     +0.37
75| 1600  librivox       -2.86       -2.83     +0.04
76| 1300  hts1a          -2.15       -1.92     +0.23
77| 1300  librivox       -2.81       -2.57     +0.24
78|
79|Encoder isolated (fixed bits into the *reference* decoder): still >= float
80|(+0.01 .. +0.37 dB).  So the fixed-point port loses no accuracy; on hts1a it
81|measurably gains.  There is nothing to recover by raising precision.
82|
83|Bitstream deviation vs the reference is large (87/1200 bytes, 3200 hts1a) but
84|is decision-boundary and design divergence, not quantiser noise growth - hence
85|the README's "33.7 % of frames differ" is not an accuracy statement.
86|
87|Decoder level vs reference on identical bits: 0.9916 (-0.07 dB).  OK.
88|
89|Measured accuracy levers, all negative or neutral:
90|  * round-to-nearest at the Q31 FFT butterfly sites (fft_fixed.c 176-181,
91|    258-262, 306-311): raises deviation from the float reference (float does
92|    not round to Q31); reverted.
93|  * voiced harmonic-emphasis post-filter: bypassed by an intentional
94|    `if (1) return; /* NOISE-DIAG */` at src/synthesis.c:134, inherited by
95|    both branches (predates the branch point).  Enabling costs -0.17 dB hts1a
96|    segSNR and randomises low-harmonic phase.  Keep bypassed - it is also a
97|    free saving on CK803S.
98|
99|## Where the instructions actually go (per 3200 frame, CK803S, -Os)
100|
101|Per-TB profiler (csky/symprof.c: one counter per TB translation, dumped at
102|harness marker hits so phases separate). Totals reconcile with icount to
103|0.5 % (enc 2,130,735 vs p50 2,152,090; dec 2,408,528 vs 2,442,922).
104|
105|  ENCODE 2,130,735/frame              DECODE 2,408,528/frame
106|  __muldi3 + its counter wrap 54.1%   __muldi3 + wrap            49.9%
107|  fft_complex                  17.7%  fft_complex                23.3%
108|  fft_real_fwd512               4.6%  aks_to_mag2                 4.6%
109|  speech_to_uq_lsps             3.7%  fft_real_fwd512             4.0%
110|  analyse_one_frame             3.3%  fp_isqrt64                  3.2%
111|  hs_pitch_refinement           3.2%  memcpy+memset               5.3%
112|  memcpy+memset                 4.7%  fft_real_inv512             2.4%
113|  nlp                           2.1%  fp_exp2_q31                 1.5%
114|  fp_isqrt64                    1.9%  fp_log2_q16                 1.2%
115|  cheb_poly_eva                 1.8%  __ashldi3 + wrap            1.4%
116|
117|Call rates from the harness counters: 35,187 __muldi3 calls per encode frame,
118|37,116 per decode frame, at 32.8 guest instructions each (25-instruction
119|libgcc body + wrapper + bsr/rts).  Divisions: 114 per frame = 0.2 %.
120|Cold init (encoder_init + decoder_init) is 423,404 instructions = 2.5 ms
121|at 168 MHz / CPI 1.0 - startup is not a problem.
122|memcpy+memset here is the harness's byte-at-a-time freelib, so ~4-5 % of both
123|columns is rig, not codec.
124|
125|## Measured: -O2 instead of -Os
126|Whole-run icount 322,472,154 -> 307,521,120 (-4.6 %), all six FNV checksums
127|identical (BITS3200 0x6acf9446, SPCH3200 0xd5b13a08, ...), and every 64-bit
128|shift helper call disappears (33,445 per phase -> 0).  Costs 5,496 bytes of
129|text (76,620 -> 82,116).
130|
131|## Reduction ranking for 3200
132|1. libgcc 64-bit multiply: 54 % of encode, 50 % of decode. 134 `(int64_t)`
133|   sites: lpc.c 42, analysis.c 25, synthesis.c 22, nlp.c 16, quantise.c 10,
134|   fft_fixed.c 8, interp.c 7.  CK803S `mult` is 32x32->32-low only, so the
135|   fix is a hand sequence (split into 16-bit halves, 3-4 `mult`, combine):
136|   ~8-12 insns for the high-word-only cases, ~15 for a full product, with no
137|   call overhead.  Projects to encode 2.13M -> ~1.3-1.4M and decode 2.41M ->
138|   ~1.5-1.6M, i.e. worst case 14.2/15.3 ms -> ~9.5/10.5 ms at CPI 1.0.
139|   Arithmetic-identical if the sequence is validated against libgcc over test
140|   vectors, so bit-exactness is preserved.
141|2. FFT butterflies (18-23 %): the first and last stages have twiddles 1 and
142|   +/-j, which need no multiply at all - hoisting those is arithmetic
143|   preserving and removes 25 % of the complex multiplies of a 256-point FFT.
144|   A bit-reversal lookup table instead of the recomputed permutation is a
145|   further ~1-2 %.  Radix-4 would cut more but changes rounding, which breaks
146|   the bit-exactness verified above - do not do it casually.
147|3. -O2: free 4.6 %, see above.
148|4. fp_isqrt64 + fp_log2_q16 + fp_exp2_q31 = 6 % of decode: 32-bit isqrt with
149|   two Newton steps, and table+interp for log2/exp2.
150|5. Not worth touching: division (0.2 %), rate (M17 mandates 3200).
151|
152|## Option 1: replacing libgcc __muldi3 with 32-bit-only primitives

CK803S has `mult` (32x32 -> LOW 32) only, so every `(int64_t)a*b` costs a
`__muldi3` call: **33 guest instructions** (25 helper + 8 call/ret), measured
by QEMU icount with a `bsr`-site instruction callback.  Call-site attribution via
a plugin reading r15 (return address) at helper entry put it at 43.8 % of encode
and 40.0 % of decode instructions, with `fft_complex` alone 46.5 % of the encode
calls and 65.9 % of the decode calls (four products per butterfly, 4,096
butterflies per transform).

`inc/fx_mul.h` does the same arithmetic with 32-bit multiplies by splitting the
operands into 16-bit halves (mandatory: CK803S has no `mulhi`/UMULL), plus a
hi/lo pair accumulator for loops that sum products.  Covered by
`csky/fx_mul_test.c` (146,277,128 exhaustive `fx_mulhi` cases),
`csky/fx_mul_hdr_test.c` (43,052,213 cases, every shift width 0..63) and the
on-target probe `csky/tiny/fx.c` (6,750,856 cases, 0 mismatches).

Converted: `fft_fixed.c` (butterfly macro, both 512-point real-FFT unpack loops,
and the unity-twiddle butterflies) and `nlp.c` (polyphase FIR accumulator,
decimation window, notch, DC term).  `BUTTERFLY_UNITY` handles the `j = 0`
butterfly of every stage, whose twiddle is exactly `(2^31-1, 0)`: 255 of the
1024 butterflies per transform plus the whole `len == 2` stage, with no products
and no twiddle-table fetch.

Two bugs that only a hash check could catch:

* `fx_mpy_shr()` first handled only `s <= 32`; NLP's block-floating-point shift
  reaches 48, so `32 - s` was an out-of-range shift count on frames with a large
  FIR peak.  The header test passed because it swept only `s <= 32` - it now
  sweeps 0..63 for every product helper.  Lesson: a fixed-point helper test must
  cover the shift range the callers can produce, not the range that seems
  natural.
* The unity twiddle is not the identity under Q31 truncation:
  `(v*(2^31-1)) >> 31 == v - ceil(v/2^31)`, i.e. `v-1` for `v > 0`, `v+1` for
  `v == INT32_MIN`, `v` otherwise.  Unscaled FFT stages do reach `INT32_MIN`;
  `fx_q31_maxmul()` is proven over all 2^32 inputs.

Final numbers: canonical bench (`N_SAMPLES 24000`, 600 measured frames, `-Os`,
QEMU `ck803s`, icount), baseline = pristine HEAD rebuilt in the same tree.

| task | baseline mean | now | delta | worst baseline | worst now | ms @168 CPI 1 | worst CPI | mean CPI |
|---|---|---|---|---|---|---|---|---|
| enc3200 | 2,156,422 | 1,752,321 | -18.7 % | 2,344,180 | 1,940,360 | 11.55 | 1.73 | 1.92 |
| dec3200 | 2,444,781 | 1,859,989 | -23.9 % | 2,562,828 | 1,980,216 | 11.79 | 1.70 | 1.80 |
| enc1600 | 4,309,479 | 3,501,278 | -18.8 % | 4,659,394 | 3,852,525 | 22.93 | 1.74 | 1.92 |
| dec1600 | 4,890,374 | 3,720,526 | -23.9 % | 5,082,737 | 3,912,622 | 23.29 | 1.72 | 1.81 |
| enc1300 | 3,940,940 | 3,132,739 | -20.5 % | 4,298,723 | 3,491,854 | 20.78 | 1.95 | 2.15 |
| dec1300 | 4,913,236 | 3,743,522 | -23.8 % | 5,126,278 | 3,958,147 | 23.56 | 1.70 | 1.79 |

Whole bench run 2,099,708,906 -> 1,642,281,406 instructions (-21.8 %).  M17
consequence: at CPI 1.0 each 20 ms frame leaves 8.4 ms (encode) or 8.2 ms
(decode) for the 4FSK demodulator, the two rate-1/2 K=9 Viterbi decodes and the
UI, and the codec alone still fits at CPI 1.5 - before this it needed CPI <= 1.4
(encode) and 1.3 (decode) with nothing else running.

Verified bit-exact against that pristine rebuild: BITS3200 0x6b4c945d,
SPCH3200 0x77cfc68b, BITS1600 0xfd3ae40f, SPCH1600 0x8777305c, BITS1300
0xc1e0baaa, SPCH1300 0x6a7320c9 - all unchanged; host LibriVox 3200 bitstream
byte-identical; `ctest` (c2vhftest) passes.  Text size 76,632 -> 76,572 bytes.

Remaining `__muldi3` calls per 3200 frame: 11,832 encode (was 35,214), 6,586
decode (was 37,290).  Next candidates by measured count: `speech_to_uq_lsps`
3,704/f, `hs_pitch_refinement` 3,246/f, `aks_to_mag2` 2,872/f (decode),
`analyse_one_frame` 2,561/f, `lsp_to_lpc` 2,486/f, `cheb_poly_eva` 2,246/f.

## Ideas reviewed from pskillen/c2fx (2026-11-27)

Independent clean-room Codec2 3200; its 0.2.1 release notes four bit-identical
decoder speed-ups (1.29M -> 0.93M cycles/frame on a Cortex-M4 simulator, -28 %).
Reviewed against this tree:

* `c2fx_mulshr16_split` - two hardware multiplies for `(x*c) >> s` when the
  coefficient is 16-bit: `(x>>16)*c*2^(16-s) + (((x&0xFFFF)*c) >> s)`.  Borrowed
  as `fx_mpy16_shr()`; verified here against the int64 reference over
  211,150,980 edge and random operands.  Valid only for |c| <= 2^16 and s <= 16,
  so it fits Q15 windows/gains (NLP Hann, notch coefficient) but not the Q20 FIR
  taps or the Q31 FFT twiddles.
* Q15 twiddles would halve the FFT's multiply count (8 multiplies per complex
  twiddle multiply instead of 12) and halve the twiddle `.rodata`, which matters
  for XIP.  It is NOT bit-identical - it changes the twiddle quantisation - so it
  is a separate decision that has to be re-audited with the segSNR harness
  against upstream 1.2, not folded in here.
* Structural, and bigger than any arithmetic trick: c2fx removed a whole DFT per
  sub-frame by having synthesis read the log spectrum the envelope stage already
  computed, and merged the remaining pair of DFTs into one pass sharing the
  rotation.  This tree's `aks_to_mag2()` still runs two 512-point real FFTs per
  call (A(z) and A_gamma(z), 11 taps each) and `synthesise_one_frame()` its own
  inverse FFT.
* Zero-pruning: for an 11-tap input packed into the 256-point complex core,
  454 of 1024 butterflies (44 %) have two provably zero inputs; skipping them is
  bit-exact (zero products and `fx_q31_maxmul(0) == 0`) and they are already
  zero in place.  That is ~4 transforms per decode frame at ~30 % each.
* Their `docs/spec/c2-3200.md` is a careful independent read of the format and
  quantisers, and it lists what it does *not* know (phase model, post-filter
  exponents, coded window), so it is a cross-check, not an oracle.  `src/arch/`
  for C-SKY is still only planned there, so no kernels to reuse yet.

## Q15 twiddles (the first intentional non-bit-exact change)

Q31 twiddles force a general 32x32 -> 64 multiply, which CK803S has no
instruction for: `fx_mulhi` needs four `mult` plus carry logic per product.
Storing the twiddles Q15 in `int16_t` allows `fx_mpy16_shr()` (two `mult` per
product, form borrowed from pskillen/c2fx and verified over 211,150,980
operands) and halves the twiddle tables.  Landed in `src/fft_fixed.c`; the guest
and host outputs agree bit-for-bit with the throwaway int32-table variant, so the
`int16_t` refactor itself is neutral.

Final state of the CK803S bench (canonical 600-frame run, `-Os`, icount):

| task | pristine HEAD | after fx_mul.h | with Q15 twiddles | vs pristine | worst frame | ms @168 | worst CPI | ms @192 |
|---|---|---|---|---|---|---|---|---|
| enc3200 | 2,156,422 | 1,752,322 | 1,408,890 | -34.7 % | 1,590,009 | 9.46 | 2.11 | 8.28 |
| dec3200 | 2,444,782 | 1,859,989 | 1,347,366 | -44.9 % | 1,476,656 | 8.79 | 2.27 | 7.69 |
| enc1600 | 4,309,479 | 3,501,278 | 2,814,414 | -34.7 % | 3,167,730 | 18.86 | 2.12 | 16.50 |
| dec1600 | 4,890,375 | 3,720,526 | 2,695,336 | -44.9 % | 2,886,722 | 17.18 | 2.33 | 15.04 |
| enc1300 | 3,940,940 | 3,132,739 | 2,445,875 | -37.9 % | 2,807,059 | 16.71 | 2.39 | 14.62 |
| dec1300 | 4,913,236 | 3,743,523 | 2,717,787 | -44.7 % | 2,943,219 | 17.52 | 2.28 | 15.33 |

Whole bench run 2,099,708,906 -> 1,246,244,184 instructions.  Text 76,632 ->
75,488 bytes.  For M17 at 168 MHz the worst frame leaves 10.5 ms (encode) and
11.2 ms (decode) of the 20 ms deadline at CPI 1.0, and the codec alone survives
up to CPI 2.1-2.3 -- the range a no-cache execute-in-place core realistically
runs at.

Accuracy cost, measured with `tools/acc_audit.py` at 3200 bit/s (Q15 build minus
the bit-exact build):

| file | aligned segSNR | LSD @ -20 dB floor | LSD @ -40 | LSD @ -80 | level | encoder frames differing |
|---|---|---|---|---|---|---|
| hts1a | -0.79 dB | +0.87 dB | +0.69 | +0.50 | +0.59 dB | 13/150 (8.7 %) |
| LibriVox | +0.18 dB | +0.12 dB | +0.31 | +0.20 | +0.20 dB | 115/1399 (8.2 %) |

Absolute values still favour this tree over upstream Codec2 1.2 after the change
(hts1a, -20 dB floor: Q15 4.12 dB, bit-exact build 3.25 dB, upstream 6.71 dB;
aligned segSNR -1.99 vs -2.06 dB).  The LSD penalty does not grow as the bin
floor is pushed from -20 to -80 dB, so it is broadband twiddle quantisation at
2^-15, not deep-null noise.  Level drift of 0.2-0.6 dB is well inside the 1.5625
dB energy quantiser step.

Metric caveats worth keeping: waveform segmental SNR is a weak metric for an LPC
vocoder -- it punishes excitation-phase divergence the codec never promised, so
absolute values are near 0 dB or negative (-2 to -3 dB here) and small deltas are
file-dependent.  `tools/acc_audit.py` therefore aligns by best integer lag
(codec delay ~150 samples, and the lag it finds differs between builds, which is
itself a sign of phase divergence) and reports log-spectral distance alongside.
Compare builds at the same floor.

Canonical guest hashes for this state (these change if the twiddles change):
BITS3200 0x39cade3b, SPCH3200 0x22e675c0, BITS1600 0x2821738b, SPCH1600
0x1b7897d, BITS1300 0x3431eb80, SPCH1300 0xfb423118.  `ctest` passes.

Nothing here is committed yet.  To get the bit-exact state back: restore the four
tables to Q31 (they are generated, so `git checkout src/fft_fixed.c` from HEAD
then re-apply the `fx_mul.h` work), switch the four product sites back to
`fx_mpy2_shr`/`fx_mpy2p_shr(..., 31)`, and reinstate the three-case form of
`fx_tw_unity` that is quoted in its own comment.  Suggested commit split: one
commit for the bit-exact `fx_mul.h` + unity-peel work, a second for the Q15
tables, so the precision decision stays reversible on its own.

## Killing the rest of the 64-bit multiplies (lpc.c, analysis.c)

Canonical 600-frame numbers after `lpc` (b34e3a4) and `analysis` (088b51b), and
after the bench-local libc went word at a time - which is a libc effect, not a
codec effect, so it is listed separately:

| task | pristine HEAD | codec work | + word libc | total | worst frame | ms @168 | ms @192 | worst CPI |
|---|---|---|---|---|---|---|---|---|
| enc3200 | 2,156,422 | 1,088,569 | 1,011,314 | -53.1 % | 1,145,078 | 6.82 | 5.96 | 2.93 |
| dec3200 | 2,444,782 | 1,108,680 | 1,011,109 | -58.6 % | 1,138,656 | 6.78 | 5.93 | 2.95 |
| enc1600 | 4,309,479 | 2,173,774 | 2,020,516 | -53.1 % | 2,279,949 | 13.57 | 11.87 | 2.95 |
| dec1600 | 4,890,375 | 2,218,066 | 2,022,463 | -58.6 % | 2,212,374 | 13.17 | 11.52 | 3.04 |
| enc1300 | 3,940,940 | 1,893,484 | 1,740,818 | -55.8 % | 2,005,805 | 11.94 | 10.45 | 3.35 |
| dec1300 | 4,913,236 | 2,240,337 | 2,047,715 | -58.3 % | 2,270,254 | 13.51 | 11.82 | 2.96 |

Whole bench run 2,099,708,906 -> 914,620,819 instructions.  Guest hashes and the
Q15 set are unchanged, host bitstreams and decoded audio are byte-identical at
all three rates, `ctest` passes.  Text 76,632 -> 79,252 bytes.

Encode is now effectively free of 64-bit multiplies: `__muldi3` calls per frame
12,212 -> 6,295 (lpc) -> 105 (analysis), call sites 95 -> 58, and what is left
sits in cold paths.

### The measurement that mattered was the per-function one

Replacing `__muldi3` with the half-split in lpc.c removed 140,012 instructions
per frame of libgcc and returned 3.1 %.  `symprof` showed why: at `-Os` GCC kept
`fx_mulhi` out of line, so the bsr/rts and register save-restore reappeared as
+118,495 in `fx_mulhi` and +33,646 in `fx_mpy_shr64`.  `always_inline` on the
primitives turned -3.1 % into -15.2 % encode / -17.7 % decode for 2.4 kB of text.
Counting call sites, or even counting libgcc instructions, would have said the
change worked; only attributing every executed instruction to a function exposed
the swap.  `tools/symprof_diff.py` now does that comparison in one command, and
it needs the objdump of the ELF that produced each profile.

Range arguments, kept because "it obviously fits" was wrong twice: the lattice
state always fits int32 (0 fallbacks over hts1a and LibriVox), the
`Em * gain_q22` product usually does not (8,340 fallbacks, because e_before sums
1/A2 over 256 bins with a 1e-6 floor).  Both sites are guarded and fall back to
the wide multiply; `-DC2VHF_LPC_STATS` counts them.

### Bench libc

`memset`/`memcpy`/`memmove` in the bare-metal build were byte loops and cost
9.3 % of a decode frame; word versions with explicit alignment fixups cut that to
about 1.5 % (-7 to -9 % per frame).  Validated against `string.h` over 1,000,000
randomised cases covering sizes 0..199, alignments 0..7 and both memmove overlap
directions (`csky/freelib_test.c`; extract the generated source first, the header
of that file has the sed command).  Do not read this as a codec win: it says what
the bench's C library costs.  If the HR_C7000 SDK ships assembler memset/memcpy,
the real codec is no slower than this; if it ships byte loops, it is slower than
this table by roughly that amount.

## Pruned forward FFT for a sparse input

`aks_to_mag2()` transforms an LPC polynomial of 11 taps padded to 512 points, twice per sub-frame,
and the encoder's analysis window path never touches it.  `fft_real_fwd512_sparse()` takes `nz` and
skips what it can prove: 454 of the 1024 butterflies per transform have two zero inputs (skipped
outright - the buffer was zeroed and nothing else writes them), and 250 more have a zero *twiddled*
input, which needs no products at all because the output pair is `(u, u)`.  Liveness travels as a
sorted run list, because a per-butterfly test on CK803S costs about as much as the cheapest
butterfly.  The last two of eight stages run dense.

Decode 3200 1,011,109 -> 913,093 insns/frame (-9.7 %), cumulative -62.7 % against the
pre-optimisation tree; worst 3200 frame 6.19 ms at 168 MHz and CPI 1.  Whole bench run
869,346,692 instructions (-58.6 %).  Encode is untouched (it has no sparse transform).  Text
79,252 -> 80,760: this trades 1.5 kB of execute-in-place text for 98,000 fewer instructions per
decode frame, which on a core with no cache is not automatically a win in cycles - the instruction
count is certain, the fetch cost is not.

Bit-exact, and checked three ways: `test/fft_sparse_equiv.c` compares sparse against dense over
36,000 cases (nz 1, 2, 3, 10, 11, 12, 15, 16, 40 and 0, with INT32_MIN and INT32_MAX among the
inputs) and reports zero mismatches and zero fallbacks; host bitstreams unchanged and decoded audio
byte-identical at all three rates; guest hashes unchanged.  The unpack half was factored out into
`unpack_real_512()` and shared, so the two paths cannot drift.

The first version was worth only -2.4 %.  It decided "dense now" from the *span* of the live runs,
and the live slots of a short polynomial sit at bit-reversed positions - 0, 128, 64, 192, 32, 160 -
so the span was 193 from the very first stage and the pruner gave up immediately; the 2.4 % that
did arrive came only from deleting the 2 kB input copy and the bit-reversal pass.  Switching the
criterion to run density (`nlive >= N/2`) found the rest.  Recorded because the bug was invisible to
every correctness check that ran: the output was right in both versions.

## Removing the last libgcc 64-bit multiplies, and what the codec costs in intelligibility

`__muldi3` is gone from the library (54 call sites).  The remaining call in the
image is inside the bench rig's own counter wrapper.  The rewrites are three
kinds, and the cheap ones are the point: plain int32 with the hardware 32/32
divider where the numerator provably fits (`encode_Wo`, `encode_energy`), a shift
where the divisor is a power of two, and `fx_mul64_wide()` - the low 64 bits from
three 32x32 products - only where a factor really exceeds int32.

Two things the gate caught that no hash would have:

* `fp_acos_q24()` rewritten to int32 changed the *decoded audio* while leaving
  the *bitstream* identical.  Negating `INT32_MIN` does not fit int32, and
  `lpc.c` reaches that input (`xm * 2 == INT32_MIN`), so one LSP frequency moved.
  The function now takes the wide path for that single input.
* The first `fx_mul64_wide()` used `fx_mulhi()` for the halves product.  That is
  the *signed* high half; the decomposition needs the unsigned one, which differs
  by the other factor whenever the low half's top bit is set.  Wrong for 5.2M of
  6M structured cases; `test/muldi_equiv.c` found it before any end-to-end test.

CK803S, `-Os`, 600-frame harness, this tree (`csky/out/ic_md.txt`):

```
task       HEAD mean     now      delta    worst frame   ms@168  ms@192   (period: 20 ms at 3200, 40 ms at 1600/1300)
enc3200    2,156,422  1,010,828    -0.1 %      1,144,511    6.81    5.96
dec3200    2,444,782    810,814   -11.2 %        923,184    5.50    4.81
enc1600    4,309,479  2,011,671    -0.4 %      2,270,963   13.52   11.83
dec1600    4,890,375  1,622,232   -11.2 %      1,786,845   10.64    9.31
enc1300    3,940,940  1,733,266    -0.4 %      1,998,115   11.89   10.41
dec1300    4,913,236  1,644,221   -11.2 %      1,846,527   10.99    9.62
whole run 2,099,708,906 -> 820,482,140  (-60.9 % against the pre-optimisation tree)
```

### Intelligibility against the float-lineage `main` branch

`tools/intelligibility.py` runs enc->dec loopback on the same input file in two
build trees and scores each output against the *unprocessed* input with
pystoi (`extended=True` for ESTOI), fs = 8 kHz.  Absolute values are low for an
LPC vocoder - STOI is calibrated for wideband speech in noise - so only the
paired difference means anything.  `d` is `main` minus the fixed-point build.

```
                          this tree      pristine fixed-point     main
                          STOI  ESTOI    STOI  ESTOI            STOI  ESTOI
hts1a    3200             0.689 0.535    0.707 0.563            0.717 0.584
librivox 3200             0.632 0.495    0.645 0.517            0.645 0.518
mean dSTOI vs main        +0.021          +0.006                -
mean dESTOI vs main       +0.036          +0.013                -
```

Bitstreams are identical between the two branches on every file and mode, so this
is entirely a decoder-reconstruction difference.  Decomposition, by rebuilding
the same tree with the pre-Q15 transform (`csky/out/ic_nq.txt`):

* **+0.006 STOI / +0.013 ESTOI predates all of this work** - it is the cost of
  the fixed-point lineage, present in the tree before the first commit here.
* **the other +0.016 STOI / +0.025 ESTOI is the Q15 twiddles**, and nothing else.
  With the transform made exact again the numbers reproduce the pristine build to
  four decimal places on all six file x mode cells, which is also the cleanest
  proof that the multiply, sparse-FFT, libc and quantiser work changed no bit.

Mitigations considered:

* Round-to-nearest twiddle tables: already in place (table `k=2` is 32729, not
  the truncated 32728), and unity twiddles are already special-cased so they are
  exactly 1.0 rather than 1 - 2^-15.
* Round-to-nearest at the butterfly products, and the synthesis post-filter: both
  tried earlier, neither improved segmental SNR.
* Reverting Q15.  Measured on the same tree: encode +41 %, decode +93 %.  The
  first reading of this - "it misses the frame deadline" - was wrong, and the
  correction is worth writing down because the modes do not share a period:
  `CODEC2_VHF_SAMPLES_PER_FRAME_3200` is 160 samples (20 ms) while the 1600 and
  1300 modes are 320 samples (40 ms), so their budget is 6.72M cycles at 168 MHz,
  not 3.36M.  Against the correct periods the revert fits everywhere:

  ```
  direction  mode   period   worst frame now (share)   worst frame no-Q15 (share)
  encode     3200    20 ms        6.81 ms  (34.1 %)         9.32 ms  (46.6 %)
  encode     1600    40 ms       13.52 ms  (33.8 %)        18.49 ms  (46.2 %)
  encode     1300    40 ms       11.89 ms  (29.7 %)        16.87 ms  (42.2 %)
  decode     3200    20 ms        5.50 ms  (27.5 %)        10.02 ms  (50.1 %)
  decode     1600    40 ms       10.64 ms  (26.6 %)        19.70 ms  (49.3 %)
  decode     1300    40 ms       10.99 ms  (27.5 %)        20.04 ms  (50.1 %)
  ```

  CPI headroom against the period on this tree (budget cycles / worst frame): 2.94
  enc3200, 3.64 dec3200, 2.96 / 3.76 at 1600, 3.36 / 3.64 at 1300.

  So the revert is a CPU-share decision, not a deadline miss.  It takes Codec2
  from about a quarter of a core to about a half, per direction - encode on TX,
  decode on RX, never both, since M17 is half duplex.  At 192 MHz the same worst
  frames are 41-44 % of the period.  Whether half a core is spare on the C7000
  next to the M17 modem, USB audio and VAD is a silicon measurement, and it is the
  same unresolved CPI question that qualifies every other FITS statement here.
* A hybrid - Q31 twiddles only in the real-FFT unpack stage, where the error
  reaches A[m] directly - costs about 0.3 % of a decode frame, but the recovery
  is bounded by that stage's share of the injected error, roughly a ninth: order
  0.002 STOI.  Not implemented, not measured.

Conclusion taken, and its real basis: keep Q15, because half a core per direction
is a large ask next to the M17 modem, the audio path and VAD - not because the
revert breaks a deadline, which it does not.  0.021 STOI is also below the level at
which STOI differences are normally audible.  If someone measures the spare CPU on
silicon and finds it, the revert is a legitimate option and is one commit; the
hybrid above remains the cheap first probe if only part of the accuracy is wanted.
