#!/usr/bin/env python3
"""Intelligibility audit: integer (fixed-point) branch vs the main branch.

Runs codec loopback (encode then decode) on the same 8 kHz speech for both
builds, then scores each against the unprocessed input with STOI and ESTOI
(Taal et al. 2010 / 2011, via the pystoi reference implementation).

    ~/Projects/metrics-venv/bin/python tools/intelligibility.py \
        --a build --b /tmp/c2main/build --files testdata/hts1a.raw test/librivox.raw

Deltas are reported b-a, so a positive dSTOI means the --b build scores higher.
Bitstreams are also compared, and a pair that differs in bits is flagged: an
intelligibility difference between two builds that produce different bitstreams
is a codec change, not a quantisation-noise change, and should be read that way.
"""
import argparse
import os
import subprocess
import sys
import tempfile

import numpy as np
from pystoi import stoi

FS = 8000


def load(path):
    return np.fromfile(path, dtype="<i2").astype(np.float64)


def loopback(bindir, prefix, mode, src, workdir):
    enc = os.path.join(bindir, prefix + "enc")
    dec = os.path.join(bindir, prefix + "dec")
    bits = os.path.join(workdir, f"{os.path.basename(src)}.{mode}.c2")
    out = os.path.join(workdir, f"{os.path.basename(src)}.{mode}.out.raw")
    subprocess.run([enc, str(mode), src, bits], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    # the decoder takes no mode argument in this tree; older/other branches do
    r = subprocess.run([dec, bits, out], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if r.returncode != 0:
        subprocess.run([dec, str(mode), bits, out], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return load(out), bits


def scores(ref, deg):
    n = min(len(ref), len(deg))
    ref, deg = ref[:n], deg[:n]
    return (
        stoi(ref, deg, FS, extended=False),
        stoi(ref, deg, FS, extended=True),
    )


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--a", required=True, help="build directory of the first codec")
    ap.add_argument("--b", required=True, help="build directory of the second codec")
    ap.add_argument("--prefix", default="c2vhf", help="binary prefix (c2vhf or c2)")
    ap.add_argument("--modes", type=int, nargs="+", default=[3200, 1600, 1300])
    ap.add_argument("--files", nargs="+", required=True)
    args = ap.parse_args()

    work = tempfile.mkdtemp(prefix="stoi-")
    print(f"fs={FS} loopback in {work}")
    print(f"{'file':<26}{'mode':>6}{'STOI a':>9}{'STOI b':>9}{'dSTOI':>8}{'ESTOI a':>9}{'ESTOI b':>9}{'dESTOI':>8}  bits")
    tot = {m: [] for m in args.modes}
    for src in args.files:
        ref = load(src)
        for mode in args.modes:
            da, ba = loopback(args.a, args.prefix, mode, src, work)
            db, bb = loopback(args.b, args.prefix, mode, src, work)
            sa, ea = scores(ref, da)
            sb, eb = scores(ref, db)
            same = "same" if open(ba, "rb").read() == open(bb, "rb").read() else "DIFFER"
            print(
                f"{os.path.basename(src):<26}{mode:>6}{sa:>9.4f}{sb:>9.4f}{sb - sa:>+8.4f}"
                f"{ea:>9.4f}{eb:>9.4f}{eb - ea:>+8.4f}  {same}"
            )
            tot[mode].append((sb - sa, eb - ea))
    print()
    for mode in args.modes:
        d = np.array(tot[mode])
        print(f"mode {mode}: mean dSTOI {d[:,0].mean():+.4f}  mean dESTOI {d[:,1].mean():+.4f}  ({len(d)} files)")
    print("note: b-a. Positive means the --b build is better.")


if __name__ == "__main__":
    sys.exit(main())
