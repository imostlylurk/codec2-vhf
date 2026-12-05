#!/usr/bin/env python3
"""Phase stats from raw icount run-<variant>.txt files (marker-diff method).

Harness emits "M <n>" cumulative instruction counts from the icount plugin,
two markers per frame, and "PHASE <tag><mode><E|D> mul div shifts" lines that
close each loop.  Sections are delimited by the PHASE lines in order.  CPI 1
at 168 MHz for the ms columns.  BITS checksums must be identical across all
variants (decode-only changes); SPCH per section is printed for host-twin
comparison.
"""
import re
import sys

FREQ = 168e6


def parse(path):
    text = open(path).read()
    secs = []          # (name, [M...])
    cur, bits, spch = [], {}, {}
    for ln in text.splitlines():
        if ln.startswith("M "):
            cur.append(int(ln[2:]))
        elif ln.startswith("PHASE "):
            secs.append((ln.split()[1], cur))
            cur = []
        elif ln.startswith("BITS"):
            k, v = ln.split()
            bits[k] = v
        elif ln.startswith("SPCH"):
            k, v = ln.split()
            spch[k] = v
    m = re.search(r"TOTAL (\d+)", text)
    frames = {}
    for name, M in secs:
        d = [M[i] - M[i - 1] for i in range(1, len(M))]
        # markers can emit as adjacent pairs (frame cost sits in the gap to
        # the next pair); marker overhead is <10 insns, frames are >=3k, so
        # thresholding extracts frame costs for either emission order
        frames[name] = [x for x in d if x >= 100]
    return frames, bits, spch, int(m.group(1)) if m else None


def stats(xs):
    xs = sorted(xs)
    n = len(xs)
    return sum(xs) / n, xs[n // 2], xs[min(n - 1, 95 * n // 100)], xs[-1]


variants = sys.argv[1:]
data = {v: parse(f"csky/out/run-{v}.txt") for v in variants}
names = list(data[variants[0]][0].keys())

print("insns per frame (p50 / avg, [n]):")
for t in names:
    row = f"{t:<8}"
    for v in variants:
        avg, p50, p95, mx = stats(data[v][0][t])
        row += f"{p50:>8} /{avg:>8.0f}[{len(data[v][0][t])}]"
    print(row)
print("\nms/frame @168MHz (p50 / worst):")
for t in names:
    row = f"{t:<8}"
    for v in variants:
        avg, p50, p95, mx = stats(data[v][0][t])
        row += f"{p50 / FREQ * 1e3:>7.2f}/{mx / FREQ * 1e3:>6.2f}"
    print(row)
print("\ndelta vs first variant (avg insns):")
for t in names:
    b = stats(data[variants[0]][0][t])[0]
    row = f"{t:<8}"
    for v in variants:
        a = stats(data[v][0][t])[0]
        row += f"{(a - b) / b * 100:>+9.1f}%"
    print(row)
print("\nBITS identical across variants:",
      all(data[v][1] == data[variants[0]][1] for v in variants),
      "TOTAL:", {v: data[v][3] for v in variants})
print("SPCH per section:")
for t in names:
    if t.endswith("D"):
        print(f"  {t:<8}", {v: data[v][2].get("SPCH" + t) for v in variants})
