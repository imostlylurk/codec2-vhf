#!/usr/bin/env bash
# Instruction-count the fixed-point codec2-vhf on QEMU's CSky CK803 model.
#   ./csky/build_csky.sh            # build, run under icount, print tables
# Flags mirror RadioFoundry's hrc7000 platform.mk (HR_C7000):
#   -mcpu=ck803s -mlittle-endian -mno-high-registers -msoft-float
set -euo pipefail
cd "$(dirname "$0")/.."
: "${CSKY_GCC:=$HOME/Projects/toolchains/csky-elf/bin/csky-elf-}"
: "${QEMU:=$HOME/Projects/toolchains/qemu-csky/bin/qemu-system-cskyv2}"
: "${QEMU_SRC:=$HOME/.hermes/cache/scratch/csky/qemu-10.2.0}"
CSKYOPT=${CSKYOPT:--Os}
OUT=csky/out
mkdir -p $OUT

[ -f $OUT/hts1a_data.c ] || python3 - "$OUT/hts1a_data.c" <<'PY'
import sys, struct
raw = open('testdata/hts1a.raw','rb').read()
n = len(raw)//2
vals = struct.unpack('<%dh' % n, raw[:n*2])
with open(sys.argv[1],'w') as f:
    f.write('#include <stdint.h>\nconst int16_t hts1a[%d] = {\n' % n)
    f.writelines('%d,' % v for v in vals)
    f.write('};\n')
PY

CPUFLAGS="-mcpu=ck803s -mlittle-endian -mno-high-registers -msoft-float $CSKYOPT"

# icount plugin against the built qemu's own header
if [ ! -f $OUT/icount.so ]; then
    cp ~/.hermes/skills/imbe-vocoder-bench/scripts/icount.c $OUT/icount.c
    gcc -O2 -shared -fPIC -I"$QEMU_SRC/include/plugins" $(pkg-config --cflags glib-2.0) \
        $OUT/icount.c -o $OUT/icount.so
fi

# library + harness. Own libc subset (-nostdlib): memset/memcpy/memmove
# from a freestanding file; syscalls stubbed; counters via --wrap.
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

csky-elf() { "$(dirname "$CSKY_GCC")/$(basename "$CSKY_GCC")$1" "${@:2}"; }

OBJS=""
for f in src/*.c csky/freelib.c csky/harness.c csky/out/hts1a_data.c; do
    o=$OUT/$(basename "$f" .c).o
    "${CSKY_GCC}gcc" $CPUFLAGS -ffreestanding -fno-stack-protector -Iinc -Ibuild -c "$f" -o "$o"
    OBJS="$OBJS $o"
done
"${CSKY_GCC}gcc" $CPUFLAGS -nostdlib -nostartfiles -T csky/memory.ld \
    -Wl,-e,_start -Wl,--gc-sections \
    -Wl,--wrap=__muldi3 -Wl,--wrap=__ashrdi3 -Wl,--wrap=__ashldi3 \
    -Wl,--wrap=__lshrdi3 -Wl,--wrap=__divdi3 -Wl,--wrap=__udivdi3 \
    $OBJS -o $OUT/bench.elf -lgcc
"${CSKY_GCC}size" $OUT/bench.elf

MARK=$( "${CSKY_GCC}nm" $OUT/bench.elf | awk '$3=="marker"{print "0x"$1}')
echo "marker=$MARK"

# host twin for checksum validation
mkdir -p csky/out-host
gcc -Os -Iinc -Ibuild src/*.c csky/host_sum.c csky/out/hts1a_data.c -o csky/out-host/host_sum
echo "== host checksums"; ./csky/out-host/host_sum

echo "== qemu run (CPU=ck860: full v2 ISA; insn stream is the ck803s codegen)"
"$QEMU" -M cskyv2 -cpu ck860 -m 16 -semihosting -display none \
    -plugin $OUT/icount.so,marker=$MARK -d plugin \
    -kernel $OUT/bench.elf > $OUT/run.txt 2>&1
python3 csky/parse_csky.py $OUT/run.txt
