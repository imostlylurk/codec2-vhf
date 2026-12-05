#include "codec2_internal.h"
#include "synthesis.h"
#include "util.h"
#include "direct_synth.h"
#include <string.h>
#ifdef C2VHF_DUMP_HOOKS
#include <stdlib.h>
#include <stdio.h>
int c2vhf_dump_on(void);
int c2vhf_dump_on(void) { return getenv("C2VHF_DUMP") != 0; }
#endif

static void make_synthesis_window(int16_t *restrict Pn)
{
	static const int n0 = N_SAMP / 2;
	static const int n1 = 3 * N_SAMP / 2;

	/* Generate Parzen window in time domain, Q15: ramp value is
	   k/(2*TW) * 2^15 = k * 32768 / (2*TW) */
	/* zero */
	memset(Pn, 0, (n0 - TW) * sizeof(int16_t));

	/* ramp up */
	for (int i = n0 - TW; i < n0 + TW; i++)
	{
		int v = (i - (n0 - TW)) * 32768 / (2 * TW);
		Pn[i] = (int16_t)(v > 32767 ? 32767 : v);
	}

	/* flat */
	for (int i = n0 + TW; i < n1 - TW; i++)
		Pn[i] = 32767;

	/* ramp down */
	for (int i = n1 - TW; i < n1 + TW; i++)
	{
		int v = ((n1 + TW) - i) * 32768 / (2 * TW);
		Pn[i] = (int16_t)(v > 32767 ? 32767 : v);
	}

	/* zero */
	memset(&Pn[n1 + TW], 0, (2 * N_SAMP - (n1 + TW)) * sizeof(int16_t));
}

static void sample_phase(
	const model_t *restrict model,
	complex_t *restrict H, /* out, Q24 */
	const complex_t *restrict A /* LPC analysis filter in freq domain, Q24 */
)
{
	/* harmonic centre bin, Q20 */
	const int32_t wo_bin_q20 = (int32_t)(((int64_t)model->Wo * FFT_BINS_PER_RAD_Q24) >> 28);

	/* Sample phase at harmonics */
	for (int m = 1; m <= model->L; m++)
	{
		int b = (int)(((int64_t)m * wo_bin_q20 + (1 << 19)) >> 20);

		// clamp b
		if (b >= FFT_ENC / 2)
			b = FFT_ENC / 2 - 1;

		/* synth filter 1/A is opposite phase to analysis filter */
		H[m].r = A[b].r;
		H[m].i = -A[b].i;
	}
}

/* Reference-equivalent phase_synth_zero_order as a phase, not a phasor:
 * angle(P[m]) = angle(H[m]) + m*ex_phase (voiced) or a random phase
 * (unvoiced), both still seen through the synthesis filter, exactly as the
 * normalised product H*Ex delivered it.  Phases are Q32 turns, so this
 * replaces a sincos, two 64-bit products, an isqrt and two 64-bit divides
 * per harmonic with one 32/32 divide and a table. */
static void phase_synth_atan(
	codec2_decoder_t *c2,
	model_t *model,
	uint32_t *ex_phase,
	const complex_t *H,      /* read at [m] as phi[m] is written (ascending) */
	uint32_t *phi            /* out: Q32 turns, in place over H */
)
{
	int32_t wo_phase = (int32_t)(((int64_t)model->Wo * PHASE_PER_RAD_Q24) >> 24);
	*ex_phase += (uint32_t)wo_phase * N_SAMP;
	uint32_t phi0 = *ex_phase;

	for (int m = 1; m <= model->L; m++)
	{
		uint32_t ph = model->voiced ? phi0 * (uint32_t)m
					    : (uint32_t)codec2_rand(&c2->next_rn) * PHASE_PER_RAND;
		phi[m] = ph + c2vhf_atan2_turns(H[m].i, H[m].r);
	}
}

static void ear_protection(int32_t *in_out, int n)
{
	int32_t max_abs = 0;

	/* find maximum sample in frame (Q8) */
	for (int i = 0; i < n; i++)
	{
		int32_t tmp = in_out[i] < 0 ? -in_out[i] : in_out[i];
		if (tmp > max_abs)
			max_abs = tmp;
	}


	if (max_abs <= 30000 << 8)
		return; // nothing to do here

	/* determine how far above set point; max_abs is Q8, so the ratio
	   (30000/max) in Q8 needs the numerator in Q16.  A Q0 ratio would
	   truncate to zero whenever attenuation fires, zeroing the frame
	   (the loud-speech dropouts). */
	int32_t r_q8 = (int32_t)(((int64_t)(30000 << 8) << 8) / max_abs); /* ratio <= 1, Q8 */

	/* If we are x dB over set point we reduce level by 2x dB */
	int64_t gain_q16 = (int64_t)r_q8 * r_q8; /* Q16 */

	for (int i = 0; i < n; i++)
		in_out[i] = (int32_t)(((int64_t)in_out[i] * gain_q16) >> 16);
}

static void synthesise(
	codec2_decoder_t *c2,
	int32_t *Sn_,			/* time domain synthesised signal, Q8 */
	const model_t *restrict model, /* ptr to model parameters for this frame */
	const int16_t *restrict Pn,	/* time domain Parzen window, Q15 */
	const complex_t *restrict P,	/* harmonic phases, Q32 turns (as uint32) */
	int shift			/* flag used to handle transition frames */
)
{
	int32_t *sw_ = (int32_t *)(c2->fft_buffer + 513); /* 512 int32 output */

	if (shift)
	{
		/* Update memories */
		memmove(Sn_, &Sn_[N_SAMP], (N_SAMP - 1) * sizeof(int32_t));
		Sn_[N_SAMP - 1] = 0;
	}

	/* P carries Q32-turn phases from phase_synth_atan: the inverse
	 * transform is one cosine table evaluation per harmonic sample,
	 * written only into the slots the overlap-add reads. */
	c2vhf_sines_fromA(sw_, c2->fft_buffer, model, (const uint32_t *)P);

	/* Overlap add to previous samples: sw_(Q4) * Pn(Q15) >> 11 -> Q8.
	   The product can reach 2^20*32767, so it must be evaluated in
	   64-bit: in 32-bit it wraps (wrong-signed samples on loud
	   speech) */
	for (int i = 0; i < N_SAMP - 1; i++)
	{
		Sn_[i] = fp_sat_add32(Sn_[i], ((int64_t)sw_[FFT_DEC - N_SAMP + 1 + i] * Pn[i]) >> 11);
	}

	int32_t *restrict dst = &Sn_[N_SAMP - 1];
	const int32_t *restrict src = sw_;
	const int16_t *restrict win = &Pn[N_SAMP - 1];

	if (shift)
	{
		for (int j = 0; j < N_SAMP + 1; j++)
			dst[j] = ((int64_t)src[j] * win[j]) >> 11;
	}
	else
	{
		for (int j = 0; j < N_SAMP + 1; j++)
			dst[j] = fp_sat_add32(dst[j], ((int64_t)src[j] * win[j]) >> 11);
	}
}

void synthesise_one_frame(
	codec2_decoder_t *c2,
	int16_t *speech,
	model_t *model)
{
	/* Aw, the A(z) spectrum aks_to_mag2() left behind, sits at the
	   start of the FFT scratch and is consumed by sample_phase().
	   H and P then share the 81 slots behind it (phase_synth_zero_order
	   reads H[m] before writing P[m], so the in-place reuse is safe);
	   both are dead again before synthesise() needs the same region
	   as its IFFT scratch. */
	complex_t *Aw = c2->fft_buffer;
	complex_t *HP = &c2->fft_buffer[257];

	sample_phase(model, HP, Aw);
	phase_synth_atan(c2, model, &c2->ex_phase, HP, (uint32_t *)HP);
	/* postfilter()'s harmonic randomisation is the NOISE-DIAG bypass in
	 * every branch of this tree and its bg_est feeds nothing else, so the
	 * call is dropped here rather than ported to phases. */
	synthesise(c2, c2->Sn_, model, c2->Pn, HP, 1);

	/* ear protection on the overlap-add output (Q8) */
	ear_protection(c2->Sn_, N_SAMP);

	for (int i = 0; i < N_SAMP; i++)
	{
		int32_t v = c2->Sn_[i] >> 8;
		if (v > 32767)
			speech[i] = 32767;
		else if (v < -32768)
			speech[i] = -32768;
		else
			speech[i] = (int16_t)v;
	}
}

void synthesis_init(codec2_decoder_t *c2)
{
	make_synthesis_window(c2->Pn);
}
