#include "codec2_internal.h"
#include "fx_mul.h"
#include "util.h"

int32_t fp_acos_q24(int32_t x)
{
	/* Q31 coefficients of the Horner polynomial.  c0 sits past INT32_MAX so it
	   stays int64; the rest fit int32, which is what lets each Horner step be a
	   32x32 -> 64 product instead of a libgcc 64x64 call. */
	static const int32_t c5 = -10160094;
	static const int32_t c4 = 43248558;
	static const int32_t c3 = -97651852;
	static const int32_t c2 = 188956439;
	static const int32_t c1 = -460667158;
	static const int64_t c0 = 3373255746LL;

	int neg = 0;
	int64_t a = x;

	if (a < -(1LL << 31))
		a = -(1LL << 31);
	if (a > (1LL << 31) - 1)
		a = (1LL << 31) - 1;
	if (a < 0) {
		a = -a;
		neg = 1;
	}

	if (a > (int64_t)INT32_MAX) {
		/* x == INT32_MIN: the one input whose magnitude does not fit int32
		   (negating -2^31 does not).  Take the wide path rather than clamping,
		   so the function stays bit-identical to the int64 original; it is a
		   cold branch, and lpc.c does reach it (xm * 2 == INT32_MIN). */
		int64_t pw = fx_mul64_wide(c5, a);
		pw = fx_mul64_wide((pw >> 31) + c4, a);
		pw = fx_mul64_wide((pw >> 31) + c3, a);
		pw = fx_mul64_wide((pw >> 31) + c2, a);
		pw = fx_mul64_wide((pw >> 31) + c1, a);
		pw = (pw >> 31) + c0;
		int64_t sw = fp_isqrt64((uint64_t)((1LL << 31) - a) << 31);
		int32_t yw = (int32_t)(fx_mul64_wide(sw, pw) >> 38);
		return neg ? (PI_Q24 - yw) : yw;
	}

	/* p = (((((c5*a + c4)*a + c3)*a + c2)*a + c1)*a + c0), Q31.  Each partial
	   (p >> 31) + c_k stays inside int32 - checked exhaustively over the int32
	   domain, see the note in csky/RESULTS.md - so every step is a 32x32 -> 64
	   product rather than a libgcc 64x64 call. */
	int64_t p = fx_mul64((int32_t)c5, (int32_t)a);
	p = fx_mul64((int32_t)((p >> 31) + c4), (int32_t)a);
	p = fx_mul64((int32_t)((p >> 31) + c3), (int32_t)a);
	p = fx_mul64((int32_t)((p >> 31) + c2), (int32_t)a);
	p = fx_mul64((int32_t)((p >> 31) + c1), (int32_t)a);
	p = (p >> 31) + c0;

	/* sqrt(1 - a) in Q31 */
	int64_t om = (1LL << 31) - a;          /* in [0, 2^31] */
	int64_t sq = fp_isqrt64((uint64_t)om << 31);   /* Q31 of sqrt(1-a) */

	/* p can exceed int32 (c0 does), so this one really is a wide multiply -
	   fx_mul64_wide is the no-call form of what libgcc would do.  The two
	   arithmetic shifts compose to one, floor-wise. */
	int64_t y = fx_mul64_wide(sq, p) >> 38;  /* radians Q24 */

	return neg ? (PI_Q24 - (int32_t)y) : (int32_t)y;
}
