# CSKY CK803S benchmark: FFT-free decode path

The decode path (direct polynomial-spectrum evaluation in aks_to_mag2,
direct sum-of-sinusoids synthesis, atan2 phase synthesis) is the only
decode path; there is no build configuration.  Rig:
`csky/cross_build.sh` (also builds the host twin), `qemu-system-cskyv2
-M smartl -cpu ck803` + icount plugin, `csky/parse_phases.py` over the
captured run output.  CPI 1 at 168 MHz.  Datasets: hts1a (150/75/75
frames) and librivox (702/351/351, `test/librivox.raw` truncated to
112320 samples).

Validation: guest BITS/SPCH checksums match the host twin bit-exactly;
BITS are unchanged from the pre-rewrite tree (encoder untouched);
c2vhftest passes.

## Decode instructions per frame (p50, worst)

Numbers below "old" are the pre-rewrite FFT decode path, measured on the
same rig for comparison; "direct" is the current path.

| task   | old        | direct     | delta avg |
|--------|-----------|------------|-----------|
| h3200D | 839 327   | 632 684    | -26.0 %   |
| h1600D | 1 693 263 | 1 275 528  | -26.6 %   |
| h1300D | 1 699 690 | 1 303 121  | -25.4 %   |
| l3200D | 779 950   | 576 317    | -27.9 %   |
| l1600D | 1 577 466 | 1 151 561  | -28.2 %   |
| l1300D | 1 569 992 | 1 152 255  | -27.7 %   |

ms/frame @168 MHz (p50/worst), direct: 3200D 3.43/5.04 (budget 20);
1600D 6.85/9.11 and 1300D 6.86/9.68 (budget 40).  Whole-workload TOTAL
(encode + decode, both datasets): 4.476 G -> 3.901 G instructions
(-12.8 %).  Flash: 82 864 -> 91 132 B text (+8.3 kB); static RAM
unchanged.

## Fidelity vs the floating point branch (tools/dec_snr.py)

snr-decode.txt holds the full table (2 files x 3 modes).  Summary: the
direct path improves decoder fidelity against the float branch in every
cell — segSNR +1.9/+2.0 dB, LSD -0.7/-0.8 dB — driven mainly by removing
the Q15-twiddle FFT cascade from the decode chain; near-null spectral
bins (which the post-filter weights at 1.2) are re-summed in Q30.

## Ear test (tools/eartest.py)

Encodes `test/librivox.raw` once and decodes the same bitstream with the
float branch, this branch, and an optional pre-rewrite build
(`--olddir`) for A/B; writes listenable WAVs (outdir `eartest/`,
`eartest1300/`):
3200: old 13.32 dB segSNR / 2.86 LSD vs float; direct 15.27 / 2.06.
1300: old 12.55 / 2.90; direct 14.43 / 2.19.  The direct WAV should read
as at least as clean as old with marginally better formant definition;
anything else is a regression.

## Port notes

Techniques and table constants derive from the DM32 project's integer
codec2 3200 decoder work (patch commit dad941c, LGPL-2.1-only,
(c) 2026 Henri Lavikainen OH6HL); see src/direct_synth.c header.  Its
upstream-float tie emulation and post-filter re-enable are deliberately
not imported.  Development bugs worth remembering:
1. `(1 << (sh-1))` at `sh == 0` is UB -> INT_MAX-saturated frames; only
   loud speech hits it.
2. Packed cos|sin table entries need the `(int16_t)` low half for real
   amplitudes.
3. Negative block shifts are required for A near `A_CLAMP_Q4`.
4. 3200 runs two synthesis calls per bitstream frame.
5. icount marker emission can pair adjacently; parse_phases.py filters
   frame diffs by magnitude.
