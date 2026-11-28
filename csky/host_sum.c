/* Host twin of csky/harness.c: computes the same BITS/SPCH checksums
 * on x86 so the CSky run can be validated bit-exactly (pure integer
 * codec: same results expected across architectures). Build with the
 * same -Os. No libgcc counters here (x86 has native mul/div). */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "codec2_vhf.h"

extern const int16_t hts1a[];
#define N_SAMPLES 24000

#define MAXF 150
static uint8_t all_bits[MAXF][8];
static int16_t out_speech[N_SAMPLES];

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

int main(void)
{
	static codec2_encoder_t enc;
	static codec2_decoder_t dec;
	const int nf3200 = N_SAMPLES / CODEC2_VHF_SAMPLES_PER_FRAME_3200;
	const int nf = N_SAMPLES / CODEC2_VHF_SAMPLES_PER_FRAME_1600;
	uint32_t h;

	codec2_vhf_encoder_init(&enc);
	h = 2166136261u;
	for (int i = 0; i < nf3200; i++) {
		codec2_vhf_encode_3200(&enc, all_bits[i], &hts1a[i * 160]);
		h = fnv(all_bits[i], 8, h);
	}
	printf("BITS3200 0x%x\n", h);
	codec2_vhf_decoder_init(&dec);
	for (int i = 0; i < nf3200; i++)
		codec2_vhf_decode_3200(&dec, &out_speech[i * 160], all_bits[i]);
	printf("SPCH3200 0x%x\n", speech_sum(out_speech, (size_t)nf3200 * 160, 2166136261u));

	codec2_vhf_encoder_init(&enc);
	h = 2166136261u;
	for (int i = 0; i < nf; i++) {
		codec2_vhf_encode_1600(&enc, all_bits[i], &hts1a[i * 320]);
		h = fnv(all_bits[i], 8, h);
	}
	printf("BITS1600 0x%x\n", h);
	codec2_vhf_decoder_init(&dec);
	for (int i = 0; i < nf; i++)
		codec2_vhf_decode_1600(&dec, &out_speech[i * 320], all_bits[i]);
	printf("SPCH1600 0x%x\n", speech_sum(out_speech, (size_t)nf * 320, 2166136261u));

	codec2_vhf_encoder_init(&enc);
	h = 2166136261u;
	for (int i = 0; i < nf; i++) {
		codec2_vhf_encode_1300(&enc, all_bits[i], &hts1a[i * 320]);
		h = fnv(all_bits[i], 8, h);
	}
	printf("BITS1300 0x%x\n", h);
	codec2_vhf_decoder_init(&dec);
	for (int i = 0; i < nf; i++)
		codec2_vhf_decode_1300(&dec, &out_speech[i * 320], all_bits[i]);
	printf("SPCH1300 0x%x\n", speech_sum(out_speech, (size_t)nf * 320, 2166136261u));
	return 0;
}
