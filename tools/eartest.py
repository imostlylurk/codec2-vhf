#!/usr/bin/env python3
"""Extended listen + measure: librivox decoded by float branch, this branch,
and (optionally) a pre-change build for A/B.

Encodes the sample once with this branch's encoder, then decodes the SAME
bitstream with:
  float  - the main (floating point) branch decoder (reference)
  direct - this branch's decoder (FFT-free)
  old    - optional --oldbase build (previous FFT-based decode) for A/B

Writes 16-bit WAVs to the output dir and prints aligned segSNR / LSD
against the float decode.

Usage: tools/eartest.py [--floatdir /tmp/c2main/build]
                        [--decdir build] [--olddir <pre-change build>]
                        [--in test/librivox.raw] [--mode 3200] [--outdir eartest]
"""
import argparse
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
from acc_audit import load_raw, best_lag, segsnr, log_spectral_distance, rms_db


def wav(path, pcm):
    import struct
    n = len(pcm)
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + n) + b"WAVEfmt " +
                struct.pack("<IHHIIHH", 16, 1, 1, 8000, 16000, 2, 16) +
                b"data" + struct.pack("<I", n) + pcm)


def decode(decdir, mode, c2, out):
    a = os.path.join(decdir, "c2vhfdec")
    try:
        subprocess.run([a, str(mode), c2, out], check=True, capture_output=True)
    except subprocess.CalledProcessError:
        subprocess.run([a, c2, out, "--mode", str(mode)], check=True,
                       capture_output=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--floatdir", default="/tmp/c2main/build")
    ap.add_argument("--decdir", default="build")
    ap.add_argument("--olddir", default=None,
                    help="pre-change build for A/B (optional)")
    ap.add_argument("--in", dest="infile", default="test/librivox.raw")
    ap.add_argument("--mode", type=int, default=3200)
    ap.add_argument("--outdir", default="eartest")
    a = ap.parse_args()
    os.makedirs(a.outdir, exist_ok=True)

    c2 = os.path.join(a.outdir, f"librivox_{a.mode}.c2")
    subprocess.run([os.path.join(a.decdir, "c2vhfenc"), str(a.mode),
                    a.infile, c2], check=True, capture_output=True)

    plans = [("float", a.floatdir), ("direct", a.decdir)]
    if a.olddir:
        plans.append(("old", a.olddir))
    outs = {}
    for tag, d in plans:
        raw = os.path.join(a.outdir, f"{tag}_{a.mode}.raw")
        decode(d, a.mode, c2, raw)
        wav(raw[:-4] + ".wav", open(raw, "rb").read())
        outs[tag] = load_raw(raw)

    print(f"mode {a.mode}: decode-vs-float (same bitstream)")
    frame = {3200: 160, 1600: 320, 1300: 320}[a.mode]
    for tag, _ in plans[1:]:
        lag = best_lag(outs["float"], outs[tag], 240, frame)
        s, _ = segsnr(outs["float"], outs[tag], lag,
                      hop=frame // 2, win=frame, gate=1.0)
        l = log_spectral_distance(outs["float"], outs[tag], lag=lag)
        if isinstance(l, tuple):
            l = l[0]
        lv = rms_db(outs["float"], outs[tag])
        print(f"  {tag:<6} segSNR {s:6.2f} dB   LSD {l:5.2f} dB   level {lv:+.2f} dB")
    print(f"\nwav files for the ear test in {a.outdir}/:")
    print("  float_<mode>.wav   reference (floating point branch)")
    print("  direct_<mode>.wav  this branch")
    if a.olddir:
        print("  old_<mode>.wav     previous decoder build (A/B)")


if __name__ == "__main__":
    main()
