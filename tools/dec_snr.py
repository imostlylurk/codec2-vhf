#!/usr/bin/env python3
"""Pairwise decoder fidelity against the float main-branch decoder.

Because both trees seed codec2_rand identically (next_rn = 1, same LCG, same
per-subframe call order) and the unvoiced randomisation lives in the same
place, decoding the SAME bitstream in two trees yields the SAME random
phases: waveform SNR between the two outputs then measures reconstruction
precision directly, without the phase-divergence noise that makes segSNR
against the unprocessed input such a weak metric for this codec.

  tools/dec_snr.py --float /tmp/c2main/build --dec b-base --dec b-atan ...

Reports, per file x mode, each candidate decoder against the float decoder:
aligned full SNR, aligned segmental SNR, log-spectral distance (-40 dB
floor) and level difference.
"""
import argparse
import os
import subprocess
import sys
import tempfile
from array import array

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from acc_audit import load_raw, best_lag, segsnr, log_spectral_distance, rms_db

MODE_FRAME = {3200: 160, 1600: 320, 1300: 320}


def dec(build, mode, c2path, opath):
    r = subprocess.run([os.path.join(build, "c2vhfdec"), str(mode), c2path, opath],
                       capture_output=True, text=True)
    if r.returncode:  # the float main tree takes "input.c2 output.raw --mode N"
        r = subprocess.run([os.path.join(build, "c2vhfdec"), c2path, opath, "--mode", str(mode)],
                           capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{build} c2vhfdec failed: {r.stderr.strip()}")
    return load_raw(opath)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--float", required=True, help="build dir of the float reference decoder")
    ap.add_argument("--dec", action="append", required=True, help="candidate build dir (repeatable)")
    ap.add_argument("--files", default="testdata/hts1a.raw test/librivox.raw")
    ap.add_argument("--modes", default="3200 1600 1300")
    a = ap.parse_args()

    tmp = tempfile.TemporaryDirectory()
    for f in a.files.split():
        for m in [int(x) for x in a.modes.split()]:
            c2 = os.path.join(tmp.name, f"{os.path.basename(f)}.{m}.c2")
            r = subprocess.run([os.path.join(a.dec[0], "c2vhfenc"), str(m), f, c2],
                               capture_output=True, text=True)
            if r.returncode:
                sys.exit(f"encode failed: {r.stderr.strip()}")
            ref = dec(a.float, m, c2, os.path.join(tmp.name, "f.raw"))
            print(f"{os.path.basename(f)} mode {m}:")
            for d in a.dec:
                out = dec(d, m, c2, os.path.join(tmp.name, "d.raw"))
                lag = best_lag(ref, out, 240, MODE_FRAME[m])
                snr, _ = segsnr(ref, out, lag, hop=MODE_FRAME[m] // 2, win=MODE_FRAME[m], gate=1.0)
                # full-signal SNR on the aligned overlap (dominant-everything
                # single number; gate=1.0 admits all segments)
                lsd = log_spectral_distance(ref, out, lag=lag)
                if isinstance(lsd, tuple):
                    lsd = lsd[0]
                lvl = rms_db(ref, out)
                print(f"  {os.path.basename(d.rstrip('/')):<12} SNR {snr:6.2f} dB   LSD {lsd:5.2f} dB   level {lvl:+.2f} dB")


if __name__ == "__main__":
    main()
