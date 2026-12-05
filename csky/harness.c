/* Bare-metal instruction-counting harness for codec2-vhf on QEMU's CSky
 * model (qemu-system-cskyv1/v2). Markers feed the icount TCG plugin;
 * __wrap_ counters attribute the int64 soft-routine calls the CSky
 * toolchain generates (no 32x32->64 multiply, no 64-bit divide).
 *
 * Phase lines ("PHASE ...") and plugin "M <n>" lines share qemu stdout.
 */
#include <stdint.h>
#include <stddef.h>
#include "codec2_vhf.h"

extern const int16_t hts1a[]; /* 24000 samples, 8 kHz s16 */
#define N_SAMPLES 24000
extern const int16_t librivox[]; /* 112320 samples, 8 kHz s16 */

/* ---------------- output: smartl UART at 0x40015000 (word writes);
 * exit: bkpt (csky-qemu overlay maps bkpt16 to the host exit) -------- */

static volatile uint32_t *const uart = (volatile uint32_t *)0x40015000;

static void sh_write0(const char *s)
{
	while (*s)
		*uart = (uint32_t)*s++;
}

static void sh_exit(int code)
{
	(void)code;
	asm volatile("bkpt");
	for (;;)
		;
}

static void put_hex(uint32_t v)
{
	static const char d[] = "0123456789abcdef";
	static char buf[11];
	int i = 10;
	buf[i] = 0;
	do
		buf[--i] = d[v & 15];
	while (v >>= 4);
	buf[--i] = 'x';
	buf[--i] = '0';
	sh_write0(&buf[i]);
}

/* Simpler: decimal into a scratch buffer */
static char line[96];
static char *emit_u(char *p, unsigned long v)
{
	char tmp[12];
	int i = 0;
	do
		tmp[i++] = '0' + v % 10;
	while (v /= 10);
	while (i)
		*p++ = tmp[--i];
	return p;
}

/* ---------------- marker for the icount plugin ---------------- */

void __attribute__((noinline)) marker(void) { asm volatile("" ::: "memory"); }

/* ---------------- wrapped libgcc counters ---------------- */

extern uint64_t __real___muldi3(uint64_t, uint64_t);
extern uint64_t __real___ashrdi3(uint64_t, int);
extern uint64_t __real___ashldi3(uint64_t, int);
extern uint64_t __real___lshrdi3(uint64_t, int);
extern uint64_t __real___divdi3(int64_t, int64_t);
extern uint64_t __real___udivdi3(uint64_t, uint64_t);

volatile unsigned long c_muldi, c_ashr, c_ashl, c_lshr, c_divdi, c_udivdi;

uint64_t __wrap___muldi3(uint64_t a, uint64_t b) { c_muldi++; return __real___muldi3(a, b); }
uint64_t __wrap___ashrdi3(uint64_t a, int s) { c_ashr++; return __real___ashrdi3(a, s); }
uint64_t __wrap___ashldi3(uint64_t a, int s) { c_ashl++; return __real___ashldi3(a, s); }
uint64_t __wrap___lshrdi3(uint64_t a, int s) { c_lshr++; return __real___lshrdi3(a, s); }
uint64_t __wrap___divdi3(int64_t a, int64_t b) { c_divdi++; return __real___divdi3(a, b); }
uint64_t __wrap___udivdi3(uint64_t a, uint64_t b) { c_udivdi++; return __real___udivdi3(a, b); }

/* ---------------- checksums (must match the host build bit-exactly) ---------------- */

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

/* ---------------- phases ---------------- */

#define MAXF 800
static uint8_t all_bits[MAXF][8];
static void bc(const char *s){ sh_write0(s); }
#define OUT_MAX 112320
static int16_t out_speech[OUT_MAX];

static void phase(const char *tag, const char *mode, char enc)
{
	    char *p = line;
	    const char *q;
	    for (q = "PHASE "; *q; q++) *p++ = *q;
	    for (q = tag; *q; q++) *p++ = *q;
	    for (q = mode; *q; q++) *p++ = *q;
	    *p++ = enc ? 'E' : 'D';
	    *p++ = ' ';
	    p = emit_u(p, c_muldi); *p++ = ' ';
	    p = emit_u(p, c_divdi + c_udivdi); *p++ = ' ';
	    p = emit_u(p, c_ashr + c_ashl + c_lshr);
	    *p++ = '\n'; *p = 0;
	    sh_write0(line);
}

/* one dataset: encode+decode loops per mode, markers around every frame,
 * BITS/SPCH checksums (tag-prefixed) for host-vs-guest bit-exactness */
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
	        c_muldi = c_divdi = c_udivdi = c_ashr = c_ashl = c_lshr = 0;
	        for (int i = 0; i < nfm; i++) {
	            if (i == 0) bc("E");
	            marker();
	            if (m == 0)
	                codec2_vhf_encode_3200(&enc, all_bits[i], &src[i * spf]);
	            else if (m == 1)
	                codec2_vhf_encode_1600(&enc, all_bits[i], &src[i * spf]);
	            else
	                codec2_vhf_encode_1300(&enc, all_bits[i], &src[i * spf]);
	            marker();
	        }
	        phase(tag, mode, 1);
	        for (int i = 0; i < nfm; i++)
	            h = fnv(all_bits[i], 8, h);
	        sh_write0("BITS"); sh_write0(nm); sh_write0(" ");
	        put_hex(h); sh_write0("\n");

	        codec2_vhf_decoder_init(&dec);
	        c_muldi = c_divdi = c_udivdi = c_ashr = c_ashl = c_lshr = 0;
	        for (int i = 0; i < nfm; i++) {
	            if (i == 0) bc("D");
	            marker();
	            if (m == 0)
	                codec2_vhf_decode_3200(&dec, &out_speech[i * spf], all_bits[i]);
	            else if (m == 1)
	                codec2_vhf_decode_1600(&dec, &out_speech[i * spf], all_bits[i]);
	            else
	                codec2_vhf_decode_1300(&dec, &out_speech[i * spf], all_bits[i]);
	            marker();
	        }
	        phase(tag, mode, 0);
	        sh_write0("SPCH"); sh_write0(nm); sh_write0(" ");
	        put_hex(speech_sum(out_speech, (size_t)nfm * spf, 2166136261u));
	        sh_write0("\n");
	    }
}

int main(void)
{
	    bc("A");
	    static codec2_encoder_t enc;
	    static codec2_decoder_t dec;
	    for (int warm = 0; warm < 2; warm++) {
	        /* warm the state (memsets, first-touch) out of frame stats */
	        codec2_vhf_encoder_init(&enc);
	        codec2_vhf_decoder_init(&dec);
	        for (int i = 0; i < 3; i++) {
	            codec2_vhf_encode_1300(&enc, all_bits[i], &hts1a[i * 320]);
	            codec2_vhf_decode_1300(&dec, out_speech, all_bits[i]);
	        }
	    }
	    bc("W"); /* warmup done */
	    run_dataset(hts1a, 24000, "h");
	    run_dataset(librivox, 112320, "l");
	    sh_write0("DONE\n");
	    sh_exit(0);
	    return 0;
}
