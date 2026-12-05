#!/usr/bin/env bash
# Shared cross-build for csky harness (used by build_csky.sh and debugging)
set -e
cd "$(dirname "$0")/.."
G=${CSKY_GCC:-$HOME/Projects/toolchains/csky-elf/bin/csky-elf-}
CSKYOPT=${CSKYOPT:--Os}
OUT=csky/out
mkdir -p $OUT
F="-mcpu=ck803s -mlittle-endian -mno-high-registers -msoft-float $CSKYOPT"

[ -f $OUT/hts1a_data.c ] || python3 - "$OUT/hts1a_data.c" <<'PY'
import sys, struct
raw = open('testdata/hts1a.raw','rb').read(); n = len(raw)//2
vals = struct.unpack('<%dh' % n, raw[:n*2])
with open(sys.argv[1],'w') as f:
    f.write('#include <stdint.h>\nconst int16_t hts1a[%d] = {\n' % n)
    f.writelines('%d,' % v for v in vals)
    f.write('};\n')
PY

[ -f $OUT/librivox_data.c ] || python3 - "$OUT/librivox_data.c" <<'PYD'
import sys, struct
raw = open('test/librivox.raw','rb').read()[:2*112320]
n = len(raw)//2
vals = struct.unpack('<%dh' % n, raw[:n*2])
with open(sys.argv[1],'w') as f:
    f.write('#include <stdint.h>\nconst int16_t librivox[%d] = {\n' % n)
    f.writelines('%d,' % v for v in vals)
    f.write('};\n')
PYD

cat > $OUT/freelib.c <<'EOF'
#include <stddef.h>
#include <stdint.h>
/* Bench-local libc.  Word at a time, because the codec moves 2 kB FFT buffers
 * around per transform and a byte loop costs four times as many instructions -
 * on a core with no cache the difference is not subtle (memset plus memcpy were
 * 9.3 % of a decode frame when both were byte loops).
 *
 * This is a stand-in for the target C library, so treat its cost as libc's, not
 * the codec's: if the HR_C7000 SDK ships byte-loop versions, the real codec is
 * slower than this bench says, and if it ships assembler versions it is no
 * faster than this.  Alignment is handled explicitly; CK803S has no unaligned
 * access. */
void *memset(void *d, int c, size_t n)
{
    unsigned char *p = d;
    while (n && ((uintptr_t)p & 3u)) { *p++ = (unsigned char)c; n--; }
    if (n >= 4) {
        uint32_t w = (uint32_t)(unsigned char)c * 0x01010101u;
        uint32_t *q = (uint32_t *)p;
        while (n >= 4) { *q++ = w; n -= 4; }
        p = (unsigned char *)q;
    }
    while (n--) *p++ = (unsigned char)c;
    return d;
}

void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *dp = d;
    const unsigned char *sp = s;
    if ((((uintptr_t)dp ^ (uintptr_t)sp) & 3u) == 0) {
        while (((uintptr_t)dp & 3u) && n) { *dp++ = *sp++; n--; }
        if (n >= 4) {
            uint32_t *q = (uint32_t *)dp;
            const uint32_t *r = (const uint32_t *)sp;
            while (n >= 4) { *q++ = *r++; n -= 4; }
            dp = (unsigned char *)q; sp = (const unsigned char *)r;
        }
    }
    while (n--) *dp++ = *sp++;
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *dp = d;
    const unsigned char *sp = s;
    /* only safe in words when the regions are far enough apart that a 4-byte
     * step cannot land inside the other side */
    if ((((uintptr_t)dp ^ (uintptr_t)sp) & 3u) == 0 && n >= 8 &&
        (dp < sp ? (sp - dp) >= 4 : (dp - sp) >= 4)) {
        if (dp < sp) {
            while (((uintptr_t)dp & 3u) && n) { *dp++ = *sp++; n--; }
            uint32_t *q = (uint32_t *)dp; const uint32_t *r = (const uint32_t *)sp;
            while (n >= 4) { *q++ = *r++; n -= 4; }
            dp = (unsigned char *)q; sp = (const unsigned char *)r;
        } else {
            dp += n; sp += n;
            while (((uintptr_t)dp & 3u) && n) { *--dp = *--sp; n--; }
            uint32_t *q = (uint32_t *)dp; const uint32_t *r = (const uint32_t *)sp;
            while (n >= 4) { n -= 4; q--; r--; *q = *r; }
            dp = (unsigned char *)q; sp = (const unsigned char *)r;
            while (n--) *--dp = *--sp;
            return d;
        }
    }
    if (dp < sp) { while (n--) *dp++ = *sp++; }
    else { dp += n; sp += n; while (n--) *--dp = *--sp; }
    return d;
}
int memcmp(const void *a, const void *b, size_t n){ const unsigned char *x=a,*y=b;
    for(size_t i=0;i<n;i++){ if(x[i]!=y[i]) return (int)x[i]-(int)y[i]; } return 0; }
EOF

${G}as -mcpu=ck803s -mlittle-endian csky/crt0.S -o $OUT/crt0.o

OBJS="$OUT/crt0.o"
for f in src/*.c $OUT/freelib.c csky/harness.c $OUT/hts1a_data.c $OUT/librivox_data.c; do
    o=$OUT/$(basename "$f" .c).o
    ${G}gcc $F -ffreestanding -fno-stack-protector -Iinc -Ibuild -c "$f" -o "$o"
    OBJS="$OBJS $o"
done
${G}gcc $F -nostdlib -nostartfiles -T csky/memory.ld \
    -Wl,-e,_start -Wl,--gc-sections \
    -Wl,--wrap=__muldi3 -Wl,--wrap=__ashrdi3 -Wl,--wrap=__ashldi3 \
    -Wl,--wrap=__lshrdi3 -Wl,--wrap=__divdi3 -Wl,--wrap=__udivdi3 \
    $OBJS -o $OUT/bench.elf -lgcc
${G}size $OUT/bench.elf
${G}nm $OUT/bench.elf | grep -w marker
${G}nm $OUT/bench.elf | grep -w _start
# host twin for bit-exactness validation of guest checksums
mkdir -p csky/out-host
gcc -Os ${HOSTEXTRA:-} -Iinc -Ibuild src/*.c csky/host_sum.c \
    $OUT/hts1a_data.c $OUT/librivox_data.c -o csky/out-host/host_sum
echo CROSS_BUILD_OK
