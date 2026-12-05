/* Host twin of csky/harness.c: computes the same BITS/SPCH checksums
 * on x86 so the CSky run can be validated bit-exactly (pure integer
 * codec: same results expected across architectures). Build with the
 * same -Os. No libgcc counters here (x86 has native mul/div). */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "codec2_vhf.h"

extern const int16_t hts1a[];
extern const int16_t librivox[];

#define MAXF 800
static uint8_t all_bits[MAXF][8];
static int16_t out_speech[112320];

static uint32_t fnv(const void *p, size_t n, uint32_t h)
{
		const uint8_t *b = p;
		for (size_t i = 0; i < n; i++)
			h = (h ^ b[i]) * 16777619u;
		return h;
}

static uint32_t speech_sum(const int16_t *s, size_t n, uint32_t acc)
{
		int64_t t = acc;
		for (size_t i = 0; i < n; i++)
			t = t * 31 + (uint16_t)s[i];
		return (uint32_t)t;
}

static void run_dataset(const int16_t *src, int nsamp, const char *tag)
{
		static codec2_encoder_t enc;
		static codec2_decoder_t dec;
		char nm[16];
		uint32_t h;

		for (int m = 0; m < 3; m++) {
			const int spf = m == 0 ? 160 : 320;
			const int nfm = nsamp / spf;
			const char *mode = m == 0 ? "3200" : (m == 1 ? "1600" : "1300");
			int k = 0;
			for (const char *t = tag; *t;) nm[k++] = *t++;
			for (const char *d = mode; *d;) nm[k++] = *d++;
			nm[k] = 0;

			codec2_vhf_encoder_init(&enc);
			h = 2166136261u;
			for (int i = 0; i < nfm; i++) {
				if (m == 0)
					codec2_vhf_encode_3200(&enc, all_bits[i], &src[i * spf]);
				else if (m == 1)
					codec2_vhf_encode_1600(&enc, all_bits[i], &src[i * spf]);
				else
					codec2_vhf_encode_1300(&enc, all_bits[i], &src[i * spf]);
				h = fnv(all_bits[i], 8, h);
			}
			printf("BITS%s 0x%x\n", nm, h);
			codec2_vhf_decoder_init(&dec);
			for (int i = 0; i < nfm; i++) {
				if (m == 0)
					codec2_vhf_decode_3200(&dec, &out_speech[i * spf], all_bits[i]);
				else if (m == 1)
					codec2_vhf_decode_1600(&dec, &out_speech[i * spf], all_bits[i]);
				else
					codec2_vhf_decode_1300(&dec, &out_speech[i * spf], all_bits[i]);
			}
			printf("SPCH%s 0x%x\n", nm,
			       speech_sum(out_speech, (size_t)nfm * spf, 2166136261u));
		}
}

int main(void)
{
		run_dataset(hts1a, 24000, "h");
		run_dataset(librivox, 112320, "l");
		return 0;
}
