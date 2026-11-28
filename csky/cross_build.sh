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

cat > $OUT/freelib.c <<'EOF'
#include <stddef.h>
#include <stdint.h>
void *memset(void *d, int c, size_t n){ unsigned char *p=d; while(n--) *p++=(unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n){ unsigned char *dp=d; const unsigned char *sp=s; while(n--) *dp++=*sp++; return d; }
void *memmove(void *d, const void *s, size_t n){ unsigned char *dp=d; const unsigned char *sp=s;
    if (dp<sp){ while(n--) *dp++=*sp++; } else { dp+=n; sp+=n; while(n--) *--dp=*--sp; } return d; }
int memcmp(const void *a, const void *b, size_t n){ const unsigned char *x=a,*y=b;
    for(size_t i=0;i<n;i++){ if(x[i]!=y[i]) return (int)x[i]-(int)y[i]; } return 0; }
EOF

${G}as -mcpu=ck803s -mlittle-endian csky/crt0.S -o $OUT/crt0.o

OBJS="$OUT/crt0.o"
for f in src/*.c $OUT/freelib.c csky/harness.c $OUT/hts1a_data.c; do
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
${G}nm $OUT/bench.elf | grep -w "marker _start"
echo CROSS_BUILD_OK
