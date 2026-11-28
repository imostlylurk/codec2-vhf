#!/usr/bin/env python3
"""Pair icount marker diffs with harness PHASE/checksum lines (CSKY run).

Per measured loop (nf frames): diffs are  frame, overhead, frame, ... ,
frame  (2*nf-1 diffs, big-first), plus one boundary diff (phase()/checksum/
re-init) between loops -> 2*nf diffs per phase.  Frame costs = diffs > SMALL.
"""
import re, sys

text = open(sys.argv[1]).read()
M = [int(v) for v in re.findall(r"^M (\d+)$", text, re.M)]
phases = re.findall(r"PHASE (\d+)([ED]) (\d+) (\d+) (\d+)", text)
bits = dict(re.findall(r"BITS(\d+) (0x[0-9a-f]+)", text))
spch = dict(re.findall(r"SPCH(\d+) (0x[0-9a-f]+)", text))
total = re.search(r"^TOTAL (\d+) markers=(\d+)", text, re.M)

d_all = [M[i] - M[i - 1] for i in range(1, len(M))]
SMALL = 1000
frames = {m: 150 for m in ("3200", "1600", "1300")}


def stats(xs):
    xs = sorted(xs)
    n = len(xs)
    if not n:
        return (0, 0, 0, 0.0)
    return xs[n // 2], xs[min(n - 1, (n * 95) // 100)], xs[-1], sum(xs) / n


rows = []
# The first diff stream may start mid-pattern; align windows from the END is
# unreliable too, so scan windows of 2*nf and require exactly nf big diffs.
best = None
for skip in range(0, 3):
    idx, out, ok = skip, [], True
    for mode, kind, muldi, divdi, sh in phases:
        nf = frames[mode]
        seg = d_all[idx:idx + 2 * nf]
        idx += 2 * nf
        big = [x for x in seg if x > SMALL]
        if len(seg) < 2 * nf or len(big) != nf:
            ok = False
            break
        p50, p95, mx, avg = stats(big)
        out.append((("enc " if kind == "E" else "dec ") + mode, avg, p50, p95,
                    mx, int(muldi) / nf, int(divdi) / nf, int(sh) / nf))
    if ok:
        best = (skip, out, idx)
        break
if best is None:
    # fallback: per-phase totals only (immune to cadence)
    print("cadence unresolvable; per-phase averages from window totals:")
    idx = 0
    out = []
    for mode, kind, muldi, divdi, sh in phases:
        nf = frames[mode]
        seg = d_all[idx:idx + 2 * nf]
        idx += 2 * nf
        tot = sum(x for x in seg if x > SMALL)
        out.append((("enc " if kind == "E" else "dec ") + mode, tot / nf,
                    tot / nf, 0, 0, int(muldi) / nf, int(divdi) / nf, int(sh) / nf))
    rows = out
else:
    rows = best[1]

print(f"{'task':<12}{'avg':>10}{'p50':>10}{'p95':>10}{'max':>10}"
      f"{'muldi/f':>9}{'div/f':>7}{'sh/f':>7}")
for tag, avg, p50, p95, mx, m, dv, s in rows:
    print(f"{tag:<12}{avg:>10.0f}{p50:>10.0f}{p95:>10.0f}{mx:>10.0f}"
          f"{m:>9.0f}{dv:>7.0f}{s:>7.0f}")

budget = 24e6 * 0.040  # all three modes: 40 ms frames, 24 MHz CK803S
print()
for tag, avg, p50, p95, mx, m, dv, s in rows:
    for cpi in (1.0, 1.4):
        need = p50 * cpi
        print(f"{tag:<12} CPI={cpi}: {need:>9.0f} cyc/frame vs {budget:>9.0f}"
              f" -> {'FITS' if need <= budget else 'OVER '} {need/budget*100:6.1f}%")

if total:
    print(f"\nTOTAL insns {int(total.group(1)):,} markers={total.group(2)}")
print("checksums:", {k: (bits.get(k), spch.get(k)) for k in ("3200", "1600", "1300")})
