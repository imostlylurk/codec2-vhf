/* FFT-free spectrum and synthesis for the decode side.  Techniques and
 * table constants derived from the DM32 project's integer codec2 3200
 * decoder (donttellmeimcute/DM32-nxdn-p25, patch commit dad941c),
 * LGPL-2.1-only, (c) 2026 Henri Lavikainen OH6HL; re-implemented and
 * re-scaled from its Q20 LPC convention to this tree's Q24 and wired to
 * codec2-vhf's data layout.  Its upstream-float tie emulation is
 * deliberately not imported. */
#include "codec2_internal.h"
#include "direct_synth.h"
#include "fp_math.h"
#include "fx_mul.h"

#include <string.h>


#define NBIN (FFT_ENC / 2)
/* Clamp so e_before's exp2 cannot exceed int64; the transform path's floor
 * (A2_FLOOR_Q48 on |A|^2) puts L2A2 no lower than about -(20 << 16). */
#define L2A2_MIN (-(20 << 16))

/* The inner loops of their own (their own registers) and, with GCC, at -O2
 * in an -Os build (DM32: about a third fewer instructions there). */
#if defined(__GNUC__) && !defined(__clang__) && !defined(C2VHF_DEC_NO_O2)
#define HOT __attribute__((noinline, optimize("O2")))
#else
#define HOT __attribute__((noinline))
#endif

#include "ds_tables.inc"

static inline int32_t ds_sat(int32_t v, int32_t lim)
{
	return v > lim ? lim : v < -lim ? -lim : v;
}

/* (a*c + 2^14) >> 15, while (a >> 15) * c fits in 32 bits */
static inline int32_t ds_mulr15(int32_t a, int32_t c)
{
	return (a >> 15) * c + (((a & 0x7fff) * c + 16384) >> 15);
}

/* a*c for a Q30 c, rounded, in a's format; |a| < 2^27 */
static inline int32_t ds_mulq30(int32_t a, int32_t c)
{
	return ds_mulr15(a, c >> 15) + ((ds_mulr15(a, c & 0x7fff) + 16384) >> 15);
}

/* cos(2*pi*i/512), Q30 */
static inline int32_t ds_cos512(unsigned i)
{
	unsigned j = (2 * i) & 1023;
	return ds_half_cos_q30[j <= 512 ? j : 1024 - j];
}

uint32_t c2vhf_atan2_turns(int32_t y, int32_t x)
{
	uint32_t ax = x < 0 ? 0u - (uint32_t)x : (uint32_t)x, ay = y < 0 ? 0u - (uint32_t)y : (uint32_t)y;
	uint32_t m = ax | ay;

	if (m == 0)
		return 0;
	int s = 17 - __builtin_clz(m); /* the larger to 15 bits */
	if (s > 0) {
		ax >>= s;
		ay >>= s;
	} else {
		ax <<= -s;
		ay <<= -s;
	}
	int swap = ay > ax;
	uint32_t t = swap ? (ax << 16) / ay : (ay << 16) / ax; /* 0..65536 */
	unsigned i = t >> 8, f = t & 255;
	uint32_t a = i >= 256 ? ds_atan_q32[256]
			  : ds_atan_q32[i] + (((ds_atan_q32[i + 1] - ds_atan_q32[i]) * f) >> 8);
	if (swap)
		a = (1u << 30) - a;
	if (x < 0)
		a = (1u << 31) - a;
	return y < 0 ? 0u - a : a;
}


_Static_assert(LPCPF_GAMMA_Q30 == (1 << 29), "wq shifts assume gamma == 1/2");

/* log2(re^2 + im^2 + eps), raw units, Q16; the table is fp_math's, so the
 * log error matches the transform path's rather than DM32's finer one. */
static int32_t ds_log2_power(int32_t re, int32_t im, uint32_t eps)
{
	uint32_t ar = re < 0 ? 0u - (uint32_t)re : (uint32_t)re, ai = im < 0 ? 0u - (uint32_t)im : (uint32_t)im;
	uint32_t m = ar | ai;
	int s = m >> 15 ? 17 - __builtin_clz(m) : 0;

	ar >>= s;
	ai >>= s;
	uint32_t p = ar * ar + ai * ai + (2 * s < 32 ? eps >> (2 * s) : 0);
	return p ? (int32_t)fp_log2_q16((int64_t)p) + (2 * s << 16) : L2A2_MIN;
}

/* A(e^jw) at bin b, Q24 precision: Q30 cosines times the Q24 coefficients */
static void ds_dft24(const int32_t *a, int b, int32_t *re, int32_t *im)
{
	int32_t r = a[0], m = 0;
	unsigned idx = 0;

	for (int k = 1; k <= LPC_ORD; k++) {
		idx += b;
		r += ds_mulq30(a[k], ds_cos512(idx));
		m -= ds_mulq30(a[k], ds_cos512(idx - 128));
	}
	*re = r;
	*im = m;
}

HOT void c2vhf_spectrum(const int32_t *ak, cpx_q_t *Aw, int32_t *Pw,
			int64_t *e_before_out, int64_t *e_after_out)
{
	int32_t a[LPC_ORD + 1], a16[LPC_ORD + 1], wq[LPC_ORD + 1], lw[NBIN / 4 + 1], amax = 0;

	for (int k = 0; k <= LPC_ORD; k++) {
		a[k] = ds_sat(ak[k], 1 << 29);
		wq[k] = ds_sat((a[k] >> k) >> 12, 32767); /* a*gamma^k, Q12; gamma = 1/2 */
		int32_t mag = a[k] < 0 ? -a[k] : a[k];
		if (mag > amax)
			amax = mag;
	}

	/* log2 |W|^2 at bins 0, 4, ... 256: W's zeros sit at half the radius of
	 * A's, so its log spectrum is smooth over tens of bins and is taken
	 * every fourth bin and interpolated. */
	for (int j = 0; j <= NBIN / 4; j++) {
		int32_t wr = wq[0] << 11, wi = 0; /* Q23 */
		unsigned idx = 0;

		for (int k = 1; k <= LPC_ORD; k++) {
			idx = (idx + 8 * j) & 1023;
			int32_t v = ds_cs_q15[idx];
			wr += (wq[k] * (int16_t)v) >> 4;
			wi -= (wq[k] * (v >> 16)) >> 4;
		}
		lw[j] = ds_log2_power(wr, wi, 0) - (46 << 16);
	}

	int sa = 17 - __builtin_clz((uint32_t)amax); /* amax >= a[0] = 2^24 */
	for (int k = 0; k <= LPC_ORD; k++)
		a16[k] = a[k] >> sa;
	int32_t thr = (amax >> sa) << 8; /* amax/16 in the cheap sum's units, A * 2^(36-sa) */
	int64_t e_before = 0, e_after = 0;

	for (int i = 0; i <= NBIN / 2; i++) {
		int32_t er = a16[0] << 12, ei = 0, or_ = 0, oi = 0; /* even and odd taps */
		unsigned step = 2 * i, idx = 0;

		for (int k = 1; k <= LPC_ORD; k += 2) {
			idx = (idx + step) & 1023;
			int32_t v = ds_cs_q15[idx];
			or_ += (a16[k] * (int16_t)v) >> 3;
			oi -= (a16[k] * (v >> 16)) >> 3;
			idx = (idx + step) & 1023;
			v = ds_cs_q15[idx];
			er += (a16[k + 1] * (int16_t)v) >> 3;
			ei -= (a16[k + 1] * (v >> 16)) >> 3;
		}
		for (int half = 0; half < 2; half++) {
			int b = half ? NBIN - i : i;
			int32_t r = half ? er - or_ : er + or_, m = half ? oi - ei : ei + oi, la2;

			if (half && b == i)
				continue;
			/* Near a formant peak |A| is a small difference of large
			 * terms: a bin under 1/16 of the largest coefficient is
			 * summed again from Q30 cosines and Q24 coefficients. */
			if (r < thr && r > -thr && m < thr && m > -thr) {
				ds_dft24(a, b, &r, &m);
				la2 = ds_log2_power(r, m, A2_FLOOR_Q48) - (48 << 16);
			} else {
				la2 = ds_log2_power(r, m, 0) - ((72 - 2 * sa) << 16);
			}
			if (la2 < L2A2_MIN)
				la2 = L2A2_MIN;
			Aw[b].r = r;
			Aw[b].i = m;
			if (b == NBIN)
				continue;
			int32_t w0 = lw[b >> 2], l2g = w0 + (((lw[(b >> 2) + 1] - w0) * (b & 3)) >> 2);

			/* logPw = 0.2*L2A2g - 1.2*L2A2 (the tree's post filter weights) */
			int64_t logPw = fx_mpy2_shr(PWR_A2G_Q16, l2g, PWR_A2_Q16, la2, 16);
			if (logPw > (23 << 16))
				logPw = 23 << 16;
			int32_t pw = (int32_t)(fp_exp2_q31((int32_t)logPw) >> 23); /* Q8 */
			Pw[b] = pw;
			e_after += pw;
			e_before += fp_exp2_q31((int32_t)(-la2)) >> 23;
		}
	}
	*e_before_out = e_before;
	*e_after_out = e_after;
}

#define SW_TAIL0 (FFT_DEC - N_SAMP + 1) /* 433: first negative-side sample the OLA reads */
#define SW_TAILN (N_SAMP - 1)           /* 79  */
#define ACC_OFF  (N_SAMP + 2)           /* the accumulator lives in sw_'s dead middle */

/* Block format: amplitudes share a shift that keeps every one under 2^14, so
 * the product with a Q15 table entry fits int32.  The shift is negative for
 * loud frames (amplitudes get truncated, as in the source decoder's block
 * form); the accumulator holds the window-pre
 * OLA samples scaled by 2^sh in Q4.  A is bounded by A_CLAMP_Q4 = 2^20, so
 * sh >= -7 and the accumulator and rescale fit int32. */
static inline int ds_block_shift(int32_t mxa)
{
	int bl = mxa > 0 ? 32 - __builtin_clz((uint32_t)mxa) : 1; /* bits of max */
	int sh = 14 - bl;
	return sh < -7 ? -7 : sh > 28 ? 28 : sh;
}

static inline int32_t ds_rescale(int32_t v, int sh)
{
	return sh >= 0 ? v << sh : (v + (1 << (-sh - 1))) >> (-sh);
}

/* inverse of ds_rescale for the accumulator, rounded */
static inline int32_t ds_unscale(int32_t v, int sh)
{
	return sh >= 0 ? (v + (sh ? 1 << (sh - 1) : 0)) >> sh : v << (-sh);
}

HOT void c2vhf_sines_fromA(int32_t *sw, cpx_q_t *stage, const model_t *model,
			   const uint32_t *phi)
{
	/* Bins hold one harmonic each, last write wins (the reference assigns
	 * Sw_[b] rather than accumulating); staged in the caller's dead A(z)
	 * bins: re = amplitude Q4, im = phase Q32 turns. */
	memset(stage, 0, NBIN * sizeof stage[0]);
	memset(sw, 0, (N_SAMP + 1) * sizeof sw[0]);
	memset(&sw[SW_TAIL0], 0, SW_TAILN * sizeof sw[0]);

	int32_t mxa = 0;
	int64_t wo_bin_q20 = fx_mpy_shr64(model->Wo, FFT_BINS_PER_RAD_Q24, 28);
	for (int m = 1; m <= model->L; m++) {
		int b = (int)(((int64_t)m * wo_bin_q20 + (1 << 19)) >> 20);
		if (b > (FFT_DEC / 2) - 1)
			b = (FFT_DEC / 2) - 1;
		stage[b].r = model->A[m];
		stage[b].i = (int32_t)phi[m];
		if (model->A[m] > mxa)
			mxa = model->A[m];
	}
	if (mxa == 0)
		return;

	int sh = ds_block_shift(mxa);
	int32_t *acc = &sw[ACC_OFF];
	memset(acc, 0, ((N_SAMP + 1) + SW_TAILN) * sizeof sw[0]);

	for (int b = 1; b < FFT_DEC / 2; b++) {
		int32_t a = ds_rescale(stage[b].r, sh);
		if (a == 0)
			continue;
		const int step = 2 * b;
		/* initial phase snapped to the table's 1/1024 turn, rounded */
		unsigned ph10 = ((uint32_t)stage[b].i + (1u << 21)) >> 22;
		unsigned t = ((unsigned)SW_TAIL0 * (unsigned)step + ph10) & 1023u;
		for (int i = 0; i < SW_TAILN; i++) {
			acc[(N_SAMP + 1) + i] += ((a * (int16_t)ds_cs_q15[t]) + (1 << 13)) >> 14;
			t = (t + step) & 1023;
		}
		t = ph10;
		for (int j = 0; j <= N_SAMP; j++) {
			acc[j] += ((a * (int16_t)ds_cs_q15[t]) + (1 << 13)) >> 14;
			t = (t + step) & 1023;
		}
	}
	for (int j = 0; j <= N_SAMP; j++)
		sw[j] = ds_unscale(acc[j], sh);
	for (int i = 0; i < SW_TAILN; i++)
		sw[SW_TAIL0 + i] = ds_unscale(acc[(N_SAMP + 1) + i], sh);
}

