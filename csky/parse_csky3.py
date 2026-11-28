#!/usr/bin/env python3
"""Pair icount marker diffs with harness PHASE/checksum lines (CSKY run).

Marker cadence per frame: overhead diff (loop + marker call, < ~100 insn),
then the frame diff (codec cost).  The very first overhead diff is lost
(the harness's pre-marker hit predates the plugin's first visible output),
so the diff stream is anchored by discarding a leading run of diffs that
are not a small/alternating big pattern.
"""
import re, sys

text = open(sys.argv[1]).read()
M = [int(v) for v in re.findall(r"^M (\d+)$", text, re.M)]
phases = re.findall(r"PHASE (\d+)([ED]) (\d+) (\d+) (\d+)", text)
bits = dict(re.findall(r"BITS(\d+) (0x[0-9a-f]+)", text))
spch = dict(re.findall(r"SPCH(\d+) (0x[0-9a-f]+)", text))
total = re.search(r"^TOTAL (\d+) markers=(\d+)", text, re.M)

d_all = [M[i] - M[i - 1] for i in range(1, len(M))]
SMALL = 1000  # loop + marker call overhead between frames


def anchor(diffs):
    """Return index of the first small diff of an alternating small/big stream."""
    for i in range(len(diffs) - 1):
        if diffs[i] < SMALL and diffs[i + 1] > SMALL:
            return i
    return 0


def stats(xs):
    xs = sorted(xs)
    n = len(xs)
    if not n:
        return (0, 0, 0, 0.0)
    return xs[n // 2], xs[min(n - 1, (n * 95) // 100)], xs[-1], sum(xs) / n


d_all = d_all[anchor(d_all):]
frames = {m: 150 for m in ("3200", "1600", "1300")}

print(f"{'task':<12}{'avg':>10}{'p50':>10}{'p95':>10}{'max':>10}"
      f"{'muldi/f':>9}{'div/f':>7}{'sh/f':>7}")
idx = 0
rows = []
for mode, kind, muldi, divdi, sh in phases:
    nf = frames[mode]
    seg = d_all[idx:idx + 2 * nf]
    idx += 2 * nf
    if len(seg) < 2 * nf:
        print(f"!! short segment for {mode}{kind}: {len(seg)}/{2*nf}")
        break
    cost, eps = seg[1::2], seg[0::2]
    if any(e > SMALL for e in eps):
        print(f"!! cadence drift in {mode}{kind}: max overhead diff {max(eps)}")
    p50, p95, mx, avg = stats(cost)
    tag = ("enc " if kind == "E" else "dec ") + mode
    rows.append((tag, avg, p50, p95, mx,
                 int(muldi) / nf, int(divdi) / nf, int(sh) / nf, max(eps)))
for tag, avg, p50, p95, mx, m, dv, s, eps in rows:
    print(f"{tag:<12}{avg:>10.0f}{p50:>10.0f}{p95:>10.0f}{mx:>10.0f}"
          f"{m:>9.0f}{dv:>7.0f}{s:>7.0f}  eps<={eps}")

# real-time check on a 24 MHz CK803S: all three modes frame every 40 ms
budget = 24e6 * 0.040
print()
for tag, avg, p50, p95, mx, m, dv, s, eps in rows:
    for cpi in (1.0, 1.4):
        need = p50 * cpi
        print(f"{tag:<12} CPI={cpi}: {need:>9.0f} cyc/frame vs budget "
              f"{budget:>9.0f} -> {'FITS' if need <= budget else 'OVER '}"
              f" {need/budget*100:5.1f}%")

if total:
    print(f"\nTOTAL insns {int(total.group(1)):,} markers={total.group(2)}"
          f" consumed={idx} of {len(d_all)}")
print("checksums:", {k: (bits.get(k), spch.get(k)) for k in ("3200", "1600", "1300")})
