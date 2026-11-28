#!/usr/bin/env python3
"""Segmental-SNR audit for a codec2 3200/1600 encode+decode round trip.

Written for the CK803S fixed-point work: compare the in-tree fixed-point codec
against upstream Codec2 (c2enc/c2dec), or two builds of the same codec, on the
same speech.

Metric: segmental SNR over 160-sample segments with hop 80, gated on segment
energy (a silent segment with a tiny error would otherwise dominate the mean).
Reference = the input speech. Because a codec inserts delay, the best integer
lag is found by minimising the squared error over a search window; segSNR is
reported both unaligned (what you get by comparing sample 0 to sample 0) and
aligned (the honest number). Pure stdlib on purpose - this runs anywhere the
tree builds.
"""

import argparse
import os
import subprocess
import sys
import tempfile
from array import array


def load_raw(path):
    with open(path, "rb") as f:
        data = f.read()
    a = array("h")
    a.frombytes(data)
    if sys.byteorder == "big":
        a.byteswap()
    return a


def rms_db(a, b):
    """Level of b relative to a, in dB."""
    import math

    sa = sum(x * x for x in a)
    sb = sum(x * x for x in b)
    if sa == 0 or sb == 0:
        return float("-inf")
    return 10.0 * math.log10(sb / sa)


def best_lag(ref, deg, max_lag, win):
    """Integer lag in [0, max_lag] minimising squared error over `win` samples."""
    if max_lag >= len(deg):
        max_lag = max(0, len(deg) - 1)
    n = min(win, len(ref), len(deg) - max_lag)
    if n < 160:
        return 0
    # Coarse pass of 8, then refine by 1: codec delay is tens of samples.
    def sse(lag):
        acc = 0
        for i in range(0, n, 2):
            d = ref[i] - deg[i + lag]
            acc += d * d
        return acc

    bl, best = 0, sse(0)
    lag = 8
    while lag <= max_lag:
        v = sse(lag)
        if v < best:
            best, bl = v, lag
        lag += 8
    for lag in range(max(0, bl - 8), min(max_lag, bl + 8) + 1):
        v = sse(lag)
        if v < best:
            best, bl = v, lag
    return bl


def segsnr(ref, deg, lag, hop=80, win=160, gate=2e6):
    """Segmental SNR in dB; segments with mean power below `gate` are skipped."""
    n = min(len(ref), len(deg) - lag)
    total, count = 0.0, 0
    import math

    start = 0
    while start + win <= n:
        seg_ref = ref[start : start + win]
        seg_deg = deg[start + lag : start + lag + win]
        sr = sum(x * x for x in seg_ref) / win
        if sr < gate:
            start += hop
            continue
        se = sum((a - b) * (a - b) for a, b in zip(seg_ref, seg_deg)) / win
        if se <= 0:
            se = 1e-12
        total += 10.0 * math.log10(sr / se)
        count += 1
        start += hop
    if count == 0:
        return float("nan"), 0
    return total / count, count


def _fft(a):
    """Iterative radix-2 FFT of a power-of-two complex list."""
    n = len(a)
    j = 0
    for i in range(1, n):
        bit = n >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j ^= bit
        if i < j:
            a[i], a[j] = a[j], a[i]
    import cmath
    length = 2
    while length <= n:
        step = cmath.exp(-2j * cmath.pi / length)
        for i in range(0, n, length):
            w = 1 + 0j
            for k in range(length >> 1):
                u = a[i + k]
                v = a[i + k + (length >> 1)] * w
                a[i + k] = u + v
                a[i + k + (length >> 1)] = u - v
                w *= step
        length <<= 1
    return a


def log_spectral_distance(ref, deg, lag=0, win=512, hop=128, f_lo=300.0, f_hi=4000.0, fs=8000.0,
                          floor_db=-40.0):
    """Mean log-spectral distance (dB) between two signals, phase insensitive.

    A waveform SNR punishes a vocoder for not reproducing excitation phase,
    which is not what an LPC codec promises; LSD compares the envelope only.
    Bin-wise dB difference, averaged over bins inside the speech band and over
    frames whose window has real energy.
    """
    import math

    n = min(len(ref), len(deg) - lag)
    hann = [0.5 - 0.5 * math.cos(2 * math.pi * i / win) for i in range(win)]
    lo_b = int(f_lo * win / fs)
    hi_b = int(f_hi * win / fs)
    nbins = hi_b - lo_b + 1
    total, count, eps = 0.0, 0, 1e-9
    start = 0
    while start + win <= n:
        w = ref[start : start + win]
        if sum(x * x for x in w) / win < 1e5:
            start += hop
            continue
        fa = _fft([complex(w[i] * hann[i], 0.0) for i in range(win)])
        fb = _fft([complex(deg[start + lag + i] * hann[i], 0.0) for i in range(win)])
        acc = 0.0
        # Floor 40 dB under the frame peak: formant antiresonances are deep
        # nulls whose ratio noise would otherwise dominate the mean.
        pk_a = max(abs(x) for x in fa[: hi_b + 1]) + eps
        pk_b = max(abs(x) for x in fb[: hi_b + 1]) + eps
        flin = 10.0 ** (floor_db / 20.0)
        fl_a = max(pk_a * flin, eps)
        fl_b = max(pk_b * flin, eps)
        for b in range(lo_b, hi_b + 1):
            ma = max(abs(fa[b]), fl_a)
            mb = max(abs(fb[b]), fl_b)
            d = 20.0 * math.log10(ma / mb)
            acc += d * d
        total += math.sqrt(acc / nbins)
        count += 1
        start += hop
    if count == 0:
        return float("nan"), 0
    return total / count, count


def run(cmd, env=None):
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    return r.returncode, r.stdout, r.stderr


def roundtrip(enc, dec, mode, speech, tmp, tag):
    bits = os.path.join(tmp, tag + ".c2")
    out = os.path.join(tmp, tag + ".raw")
    if enc.endswith("c2enc"):  # upstream takes the mode as its first argument
        rc, so, se = run([enc, mode, speech, bits])
    else:
        rc, so, se = run([enc, mode, speech, bits])
    if rc != 0:
        raise SystemExit(f"encode failed ({enc}): {se.strip()[:200]}")
    if dec.endswith("c2dec"):
        rc, so, se = run([dec, mode, bits, out])
    else:
        rc, so, se = run([dec, bits, out, "--mode", mode])
    if rc != 0:
        raise SystemExit(f"decode failed ({dec}): {se.strip()[:200]}")
    return bits, out


def payload_bytes(data, header):
    return data[header:]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--vhf-enc", default="build/c2vhfenc")
    ap.add_argument("--vhf-dec", default="build/c2vhfdec")
    ap.add_argument("--ref-enc", default="/usr/bin/c2enc")
    ap.add_argument("--ref-dec", default="/usr/bin/c2dec")
    ap.add_argument("--modes", default="3200,1600")
    ap.add_argument("--files", default="testdata/hts1a.raw,test/librivox.raw")
    ap.add_argument("--alt-prefix", default=None,
                    help="alternative build prefix (e.g. /tmp/q15/build) audited as a third column")
    ap.add_argument("--max-lag", type=int, default=640)
    ap.add_argument("--lag-win", type=int, default=24000)
    ap.add_argument("--lsd-floor", type=float, default=-40.0,
                    help="LSD bin floor in dB below the frame peak; -40 is the default, "
                         "use -80 to expose deep formant nulls where twiddle noise lives")
    args = ap.parse_args()

    variants = [("vhf", args.vhf_enc, args.vhf_dec), ("up", args.ref_enc, args.ref_dec)]
    if args.alt_prefix:
        variants.insert(1, ("alt", os.path.join(args.alt_prefix, "c2vhfenc"),
                            os.path.join(args.alt_prefix, "c2vhfdec")))

    frames = {"3200": 8, "1600": 8, "1300": 7}
    for mode in args.modes.split(","):
        for speech in args.files.split(","):
            ref = load_raw(speech)
            results = {}
            print(f"\n=== mode {mode}  {speech}  ({len(ref)} samples) ===")
            for tag, enc, dec in variants:
                if tag == "alt" and mode == "1300":
                    continue
                with tempfile.TemporaryDirectory() as tmp:
                    bits, out = roundtrip(enc, dec, mode, speech, tmp, tag)
                    with open(bits, "rb") as bf:
                        bits_mem = bf.read()
                    deg = load_raw(out)
                    lag = best_lag(ref, deg, args.max_lag, args.lag_win)
                    s_un, c1 = segsnr(ref, deg, 0)
                    s_al, c2 = segsnr(ref, deg, lag)
                    lvl = rms_db(ref[: len(deg)], deg)
                    lsd_v, nfr = log_spectral_distance(ref, deg, lag, floor_db=args.lsd_floor)
                    results[tag] = (bits_mem, lag, s_un, s_al, lvl, c2, lsd_v)
                    print(f"  {tag:<4} segSNR unaligned {s_un:7.2f} dB | aligned {s_al:7.2f} dB"
                          f" (lag {lag:3d}) | LSD {lsd_v:5.2f} dB ({nfr} frames)"
                          f" | level {lvl:+6.2f} dB | {c2} active segments")
            if "vhf" in results and "up" in results:
                fb = payload_bytes(results["vhf"][0], 7)
                ub = payload_bytes(results["up"][0], 7)
                n = min(len(fb), len(ub))
                fr = frames[mode]
                diff = sum(1 for i in range(0, n - n % fr, fr) if fb[i : i + fr] != ub[i : i + fr])
                tot = n // fr
                bits_diff = sum(bin(a ^ b).count("1") for a, b in zip(fb, ub))
                print(f"  bitstream vs upstream: {diff}/{tot} frames differ "
                      f"({100.0 * diff / tot:.1f} %), {bits_diff} bits total")
                print(f"  delta vhf-upstream: segSNR {results['vhf'][3] - results['up'][3]:+.3f} dB"
                      f" (aligned), LSD {results['vhf'][6] - results['up'][6]:+.3f} dB")
                if "alt" in results:
                    print(f"  delta alt-vhf:    segSNR {results['alt'][3] - results['vhf'][3]:+.3f} dB"
                          f" (aligned), LSD {results['alt'][6] - results['vhf'][6]:+.3f} dB")


if __name__ == "__main__":
    main()
