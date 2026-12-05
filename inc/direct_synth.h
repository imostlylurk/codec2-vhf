#ifndef DIRECT_SYNTH_H
#define DIRECT_SYNTH_H

/* FFT-free decoder helpers: direct evaluation of the LPC polynomial
 * spectrum and of the synthesis sum-of-sinusoids.
 *
 * Derived from the DM32 project's integer codec2 3200 decoder work
 * (patch commit dad941c), LGPL-2.1-only, (c) 2026 Henri Lavikainen;
 * re-implementation and adaptations for this tree under the same terms.
 */

#include "codec2_internal.h"

/* A(z) and A_gamma(z) spectra for aks_to_mag2(): evaluates both
 * 11-tap polynomials per bin directly (Hermitian pairs share twiddles,
 * the gamma log-spectrum is sampled every 4th bin, and near-null bins
 * of |A| are re-summed in Q30).  Writes Aw[0..256] (A spectrum, Q24
 * form as before) and Pw[0..255] (post-filtered power, Q8), plus the
 * pre/post-filter energy sums. */
void c2vhf_spectrum(const int32_t *ak, cpx_q_t *Aw, int32_t *Pw,
                    int64_t *e_before_out, int64_t *e_after_out);

/* one angle, as Q32 turns (like codec2_rand phases), from Q15-ish
 * rectangular components; no divides beyond one 32/32 */
uint32_t c2vhf_atan2_turns(int32_t y, int32_t x);

/* synthesise(): sum of sinusoids over exactly the samples the
 * overlap-add reads (sw[0..N_SAMP] and sw[433..511], Q4).  stage is a
 * caller-provided 256-bin scratch (the dead A(z) bins): re = amplitude
 * Q4 per bin, im = phase Q32 turns. */
void c2vhf_sines_fromA(int32_t *sw, cpx_q_t *stage, const model_t *model,
                       const uint32_t *phi);

#endif /* DIRECT_SYNTH_H */
