#!/usr/bin/env bash
# Run csky/out/bench.elf on csky-qemu (CK803 target overlay) with the
# icount plugin; print per-frame instruction stats.
set -euo pipefail
cd "$(dirname "$0")/.."
QEMU=${QEMU:-$HOME/.hermes/cache/scratch/csky/qemu-csky-base/build/qemu-system-cskyv2}
CPU=${CPU:-ck803}
OUT=csky/out
[ -f $OUT/bench.elf ] || bash csky/cross_build.sh
MARK=$($HOME/Projects/toolchains/csky-elf/bin/csky-elf-nm $OUT/bench.elf | awk '$3=="marker"{print "0x"$1}')
echo "marker=$MARK cpu=$CPU"
"$QEMU" -M smartl -cpu $CPU -display none \
    -serial stdio \
    -plugin $OUT/icount.so,marker=$MARK -d plugin \
    -kernel $OUT/bench.elf > $OUT/run.txt 2>&1
python3 csky/parse_csky.py $OUT/run.txt
