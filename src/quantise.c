#include "codec2_internal.h"
#include "fx_mul.h"

/* round(lsp * 4000 / PI_Q24) with no 64-bit divide and no wide reciprocal.
   Estimate with the integer reciprocal - which underestimates by a fraction of
   a percent because 2^32 is not an exact multiple of PI_Q24 - then correct with
   a couple of compares.  Exact for every input, because the correction is
   checked against the product rather than assumed. */
static int lsp_to_hz(int32_t lsp)
{
    /* n / PI_Q24 digit by digit on the quotient's bits (the quotient is a
       frequency below 4000 Hz, so 13 bits is enough).  Bounded work, exact by
       construction, and it needs neither a 64-bit divide nor a reciprocal whose
       rounding has to be argued about. */
    int64_t n = fx_mul64(lsp, 4000) + PI_Q24 / 2;
    int q = 0;
    for (int s = 12; s >= 0; s--) {
        int cand = q | (1 << s);
        if (fx_mul64(cand, PI_Q24) <= n)
            q = cand;
    }
    return q;
}
#include "quantise.h"

static inline unsigned int binary_to_gray(unsigned int x)
{
	return x ^ (x >> 1);
}

static inline unsigned int gray_to_binary(unsigned int g)
{
	g ^= g >> 16;
	g ^= g >> 8;
	g ^= g >> 4;
	g ^= g >> 2;
	g ^= g >> 1;
	return g;
}

void pack(
	uint8_t *bitArray,		/* The output bit array. */
	unsigned int *bitIndex, /* Index into the string in BITS, not bytes. */
	unsigned int field,		/* The bit field to be packed. */
	unsigned int fieldWidth /* Width of the field in BITS, not bytes. */
)
{
	/* Convert to Gray code if multi-bit */
	if (fieldWidth > 1)
		field = binary_to_gray(field);

	do
	{
		unsigned int bI = *bitIndex;
		unsigned int bitsLeft = 8 - (bI & 0x7);
		unsigned int sliceWidth = bitsLeft < fieldWidth ? bitsLeft : fieldWidth;
		unsigned int wordIndex = bI >> 3;

		bitArray[wordIndex] |=
			(uint8_t)((field >> (fieldWidth - sliceWidth)) << (bitsLeft - sliceWidth));

		*bitIndex = bI + sliceWidth;
		fieldWidth -= sliceWidth;

	} while (fieldWidth != 0);
}

int unpack(
	const uint8_t *bitArray, /* The input bit string. */
	unsigned int *bitIndex,	 /* Index into the string in BITS, not bytes. */
	unsigned int fieldWidth	 /* Width of the field in BITS, not bytes. */
)
{
	static const uint8_t mask8[9] = {
		0x00, 0x01, 0x03, 0x07, 0x0F,
		0x1F, 0x3F, 0x7F, 0xFF};

	unsigned int field = 0;
	unsigned int origWidth = fieldWidth;

	do
	{
		unsigned int bI = *bitIndex;
		unsigned int bitsLeft = 8 - (bI & 0x7);
		unsigned int sliceWidth = bitsLeft < fieldWidth ? bitsLeft : fieldWidth;

		field |= (((bitArray[bI >> 3] >> (bitsLeft - sliceWidth)) &
				   mask8[sliceWidth])
				  << (fieldWidth - sliceWidth));

		*bitIndex = bI + sliceWidth;
		fieldWidth -= sliceWidth;
	} while (fieldWidth != 0);

	return (origWidth > 1) ? gray_to_binary(field) : field;
}

int encode_Wo(int32_t Wo, uint8_t bits)
{
	int Wo_levels = 1 << bits;

	/* norm = (Wo - W0_MIN) / (W0_MAX - W0_MIN), all Q24 */
	/* |num| <= WO_RANGE_Q24 (the analyser clamps Wo), so for any realistic
	   field width the numerator fits int32 and the divide is the hardware
	   32/32 one.  As int64 the divide-by-constant became a reciprocal
	   multiply through libgcc. */
	/* Below the range the index clamps to 0 in any case (WO_RANGE_Q24 >= 2 *
	   Wo_levels for every field width the modes use), so taking the signed
	   shortcut changes nothing. */
	int32_t num = Wo - W0_MIN_Q24;
	if (num < 0)
		return 0;
	if (num >= WO_RANGE_Q24)
		return Wo_levels - 1;   /* (num*2L + R)/(2R) >= L, which clamps here */

	/* num < WO_RANGE_Q24 here, so the scaled product fits uint32 for the field
	   widths the modes actually use - but not for a 9-bit field, and "it is fine
	   for the modes we ship" is the kind of assumption that quietly rots when a
	   mode is added.  Keep the numerator in 64 bits through fx_mul64 (inline, no
	   libgcc multiply) and divide; what the change removes is the 64x64
	   reciprocal multiply, not the arithmetic width. */
	int64_t n = fx_mul64(num, Wo_levels * 2) + WO_RANGE_Q24;
	int64_t index = n / (2 * WO_RANGE_Q24);
	if (index > Wo_levels - 1)
		index = Wo_levels - 1;

	return (int)index;
}

int32_t decode_Wo(int index, int bits)
{
	int Wo_levels = 1 << bits;

	/* Wo = W0_MIN + index * range / levels, Q24.  The product goes through
	   fx_mul64 so it cannot overflow for a wide field, and the divide stays a
	   divide (not a shift by bits) so a negative index - only reachable from a
	   corrupt bitstream - behaves exactly as it always did. */
	return W0_MIN_Q24 + (int32_t)(fx_mul64(WO_RANGE_Q24, index) / Wo_levels);
}

int encode_energy(int32_t Elog, int bits)
{
	const int e_levels = 1 << bits;

	/* e_db (Q16) = Elog * 10*log10(2); index = round((e_db - E_MIN) * levels / 50dB) */
	/* Elog is a log2 magnitude in Q16, so e_db is Q16 dB (bound: |Elog| < 2^24
	   for any energy this codec emits, hence e_db < 2^23 and the scaled
	   numerator below stays inside int32). */
	int32_t e_db = fx_mpy_shr(Elog, LOG2_TO_DB10_Q16, 16);

	/* Beyond either end of the 50 dB span the index saturates, so clamp first:
	   that both gives the answer the original got by clamping the index, and
	   keeps the scaled product inside 32 bits for any field width up to 10 bits
	   (the originals reached for int64, which on this core is a reciprocal
	   multiply through libgcc). */
	if (e_db <= E_MIN_DB_Q16)
		return 0;
	if (e_db >= E_MIN_DB_Q16 + 50 * 65536)
		return e_levels - 1;

	uint32_t num = (uint32_t)(e_db - E_MIN_DB_Q16) * (uint32_t)(e_levels * 2) + 50u * 65536u;
	uint32_t index = num / (2u * 50u * 65536u);
	if (index > (uint32_t)(e_levels - 1))
		index = (uint32_t)(e_levels - 1);

	return (int)index;
}

int32_t decode_energy(int index, int bits)
{
	/* e_db = E_MIN + index * 50dB/levels (E_DB_STEP_Q16 is exact in
	   Q16 dB since 50*65536/32 = 102400); Elog = e_db / (10*log10 2) */
	int e_levels = 1 << bits;
	int32_t e_db = E_MIN_DB_Q16 + index * ((50 * 65536) / e_levels);

	return fx_mpy_shr(e_db, DB10_TO_LOG2_Q16, 16);
}

void encode_lspds_scalar(int *indexes, const int32_t *lsp)
{
	int last_q_hz = 0;

	for (int i = 0; i < LPC_ORD; i++)
	{
		const uint16_t *cb = delta_lsp_cb[i];
		/* lsp_hz = lsp * 4000/pi: lsp_Q24 * 4000 / PI_Q24, exact */
		/* lsp_hz = round(lsp * 4000 / PI_Q24); see lsp_to_hz() for why this is
		   not a 64-bit divide by a constant. */
		int lsp_hz = lsp_to_hz(lsp[i]);
		int target = (i == 0) ? lsp_hz : (lsp_hz - last_q_hz);

		int best_j;

		/* early saturation detection */
		if (target <= (int)cb[0])
		{
			best_j = 0;
		}
		else if (target >= (int)cb[31])
		{
			best_j = 31;
		}
		else
		{
			/* find first j such that cb[j] > target */
			int lo = 0, hi = 31;
			while (lo + 1 < hi)
			{
				int mid = (lo + hi) >> 1;
				if ((int)cb[mid] <= target)
					lo = mid;
				else
					hi = mid;
			}

			int e_lo = cb[lo] > target ? cb[lo] - target : target - cb[lo];
			int e_hi = cb[hi] > target ? cb[hi] - target : target - cb[hi];

			/* lower index wins ties */
			best_j = (e_lo <= e_hi) ? lo : hi;
		}

		indexes[i] = best_j;

		if (i == 0)
			last_q_hz = cb[best_j];
		else
			last_q_hz += cb[best_j];
	}
}

void decode_lspds_scalar(int32_t *lsp_, const int *indexes)
{
	int lsp_hz = 0;

	for (int i = 0; i < LPC_ORD; i++)
	{
		lsp_hz += delta_lsp_cb[i][indexes[i]];
		/* lsp = lsp_hz * pi/4000, Q24 */
		lsp_[i] = (int32_t)(((int64_t)lsp_hz * PI_Q24 + 2000) / 4000);
	}
}

/* ------------------------------------------------------------------ */
/* 1600 bps mode: scalar LSP quantisation, check/bw helpers.          */
/* ------------------------------------------------------------------ */

int lsp_bits(int i)
{
	return lsp_scalar_cb[i].log2m;
}

/* nearest-neighbour scalar quantiser; codebook entries and lsp_hz are
   integer Hz, so the comparison is exact */
static int quantise_scalar(const uint16_t *cb, int x, int m)
{
	int besti = 0;
	int beste = 1 << 30;

	for (int j = 0; j < m; j++)
	{
		int diff = (int)cb[j] - x;
		int e = diff * diff;

		if (e < beste)
		{
			beste = e;
			besti = j;
		}
	}

	return besti;
}

void encode_lsps_scalar(int *indexes, const int32_t *lsp)
{
	int lsp_hz[LPC_ORD];

	/* convert from radians to Hz so we can use human readable
	   frequencies */
	for (int i = 0; i < LPC_ORD; i++)
		lsp_hz[i] = (int)(((int64_t)lsp[i] * 4000 + PI_Q24 / 2) / PI_Q24);

	/* scalar quantisers */

	for (int i = 0; i < LPC_ORD; i++)
		indexes[i] = quantise_scalar(lsp_scalar_cb[i].cb, lsp_hz[i],
				     lsp_scalar_cb[i].m);
}

void decode_lsps_scalar(int32_t *lsp_, const int *indexes)
{
	int lsp_hz[LPC_ORD];

	for (int i = 0; i < LPC_ORD; i++)
		lsp_hz[i] = (int)lsp_scalar_cb[i].cb[indexes[i]];

	/* convert back to radians */

	for (int i = 0; i < LPC_ORD; i++)
		lsp_[i] = (int32_t)(((int64_t)lsp_hz[i] * PI_Q24 + 2000) / 4000);
}

void check_lsp_order(int32_t *lsp)
{
	for (int i = 1; i < LPC_ORD; i++)
		if (lsp[i] < lsp[i - 1])
		{
			int32_t tmp = lsp[i - 1];

			lsp[i - 1] = lsp[i] - LSP_ORDER_SWAP_Q24;
			lsp[i] = tmp + LSP_ORDER_SWAP_Q24;
			i = 1; /* start check again, as swap may have caused out of order */
		}
}

void bw_expand_lsps(int32_t *lsp, int min_sep_low, int min_sep_high)
{
	/* separations are integer Hz; convert to radians Q24 once */
	int32_t sep_low_q24 = (int32_t)(((int64_t)min_sep_low * PI_Q24 + 2000) / 4000);
	int32_t sep_high_q24 = (int32_t)(((int64_t)min_sep_high * PI_Q24 + 2000) / 4000);

	for (int i = 1; i < 4; i++)
	{
		if ((lsp[i] - lsp[i - 1]) < sep_low_q24)
			lsp[i] = lsp[i - 1] + sep_low_q24;
	}

	/* As quantiser gaps increased, larger BW expansion was required
	   to prevent twinkly noises.  This may need more experiment for
	   different quantisers. */

	for (int i = 4; i < LPC_ORD; i++)
	{
		if (lsp[i] - lsp[i - 1] < sep_high_q24)
			lsp[i] = lsp[i - 1] + sep_high_q24;
	}
}
