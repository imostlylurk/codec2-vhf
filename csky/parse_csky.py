#!/usr/bin/env python3
"""Pair icount marker diffs with harness PHASE/checksum lines.

Marker cadence: 2 per frame (pre-encode/post-encode, then
pre-decode/post-decode) per mode. PHASE lines delimit:
  phase <mode>E = after that mode's encode loop
  phase <mode>D = after that mode's decode loop
"""
import re, sys

text = open(sys.argv[1]).read()
M = [int(v) for v in re.findall(r"^M (\d+)$", text, re.M)]
phases = re.findall(r"PHASE (\d+)([ED]) (\d+) (\d+) (\d+)", text)
bits = dict(re.findall(r"BITS(\d+) (0x[0-9a-f]+)", text))
spch = dict(re.findall(r"SPCH(\d+) (0x[0-9a-f]+)", text))

# frame counts per mode
frames = {"3200": 150, "1600": 75, "1300": 75}
order = ["3200", "1600", "1300"]

d_all = [M[i] - M[i - 1] for i in range(1, len(M))]
# Cadence per loop: pre-marker, frame, post-marker  -> even diffs are
# frame costs, odd diffs are loop overhead (+ UART/init at boundaries).
idx = 0
def stats(xs):
    xs = sorted(xs)
    n = len(xs)
    return xs[n // 2], xs[min(n - 1, (n * 95) // 100)], xs[-1], sum(xs) / n

print(f"{'task':<13}{'avg':>10}{'p50':>10}{'p95':>10}{'max':>10}   muldi/frame  divdi  shifts")
pi = 0
for mode in order:
    for kind in "ED":
        # find matching phase
        while pi < len(phases) and phases[pi][0] != mode:
            pi += 1
        assert pi < len(phases) and phases[pi][1] == kind, (mode, kind, phases[pi])
        nf = frames[mode]
        seg2 = d_all[idx:idx + 2 * nf]
        idx += 2 * nf
        seg = seg2[0::2]
        eps = max(seg2[1::2]) if len(seg2) > 1 else 0
        muldi, divdi, sh = (int(x) / nf for x in phases[pi][2:5])
        p50, p95, mx, avg = stats(seg)
        print(f"{'enc' if kind=='E' else 'dec'} {mode:<9}{avg:>10.0f}{p50:>10.0f}{p95:>10.0f}{mx:>10.0f}   {muldi:>11.0f} {divdi:>7.0f} {sh:>7.0f}  (eps<={eps})")
assert idx == len(d_all), f"marker/phase mismatch: consumed {idx} of {len(d_all)} diffs"
print("checksums:", {k: (bits.get(k), spch.get(k)) for k in order})
