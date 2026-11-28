#!/usr/bin/env python3
"""Compare two symprof runs (csky/symprof.c output) function by function.

    tools/symprof_diff.py OLD_PROF OLD_DIS NEW_PROF NEW_DIS [--top N]

Each dump prints "P <vaddr> <count>" lines; the plugin accumulates executed
instructions per translation block.  Windows are the differences between the
dumps named after the marker cadence (see csky/harness.c: two markers per
frame, so frames a..b of a phase are (2a-1, 2b]).  Addresses are resolved to
function names through the matching objdump -d listing, so always pair each
profile with the disassembly of the ELF that produced it.
"""
import argparse
import bisect
import collections
import re
import sys


def parse_prof(path):
    blocks = re.split(r"=== DUMP (\w+) markers=\d+ ===\n", open(path).read())
    dumps = {}
    for i in range(1, len(blocks), 2):
        dumps[blocks[i]] = {
            int(a, 16): int(c)
            for a, c in re.findall(r"^P (0x[0-9a-f]+) (\d+)$", blocks[i + 1], re.M)
        }
    return dumps


def parse_dis(path):
    fn = []
    for ln in open(path):
        m = re.match(r"^([0-9a-f]+) <(.+)>:", ln)
        if m:
            fn.append((int(m.group(1), 16), m.group(2)))
    fn.sort()
    return fn


def resolve(fn, addr):
    j = bisect.bisect_right([a for a, _ in fn], addr) - 1
    return fn[j][1] if j >= 0 else "?"


def window(dumps, fn, start, end):
    """Per-function instruction counts for markers (start, end]."""
    a, b = dumps.get(start), dumps.get(end)
    if a is None or b is None:
        sys.exit(f"missing dump {start if a is None else end} (have: {', '.join(sorted(dumps))})")
    per = collections.Counter()
    for k, v in b.items():
        d = v - a.get(k, 0)
        if d > 0:
            per[resolve(fn, k)] += d
    return per


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("old_prof")
    ap.add_argument("old_dis")
    ap.add_argument("new_prof")
    ap.add_argument("new_dis")
    ap.add_argument("--start", default="after1")
    ap.add_argument("--end", default="after300")
    ap.add_argument("--frames", type=int, default=150)
    ap.add_argument("--top", type=int, default=22)
    a = ap.parse_args()

    od, nd = parse_prof(a.old_prof), parse_prof(a.new_prof)
    of, nf = parse_dis(a.old_dis), parse_dis(a.new_dis)
    o = window(od, of, a.start, a.end)
    n = window(nd, nf, a.start, a.end)
    so, sn = sum(o.values()), sum(n.values())

    print(f"window {a.start}..{a.end}: {so/a.frames:,.0f} -> {sn/a.frames:,.0f} insns/frame "
          f"({(sn/so-1)*100:+.1f} %)")
    print(f"{'function':<28}{'before':>10}{'after':>10}{'delta':>10}")
    for f in sorted(set(o) | set(n), key=lambda k: -(n[k] - o[k])):
        d = n[f] - o[f]
        if abs(d) / a.frames < 200:
            continue
        print(f"{f:<28}{o[f]/a.frames:>10,.0f}{n[f]/a.frames:>10,.0f}{d/a.frames:>+10,.0f}")


if __name__ == "__main__":
    main()
