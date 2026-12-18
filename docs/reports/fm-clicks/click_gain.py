# SPDX-License-Identifier: AGPL-3.0-or-later
"""click_gain.py — how much weaker a link each optional cvbs_snap filter lets the picture survive.

The filters (cvbs_snap_t.opts) are adapted from tinkerglass-mod-analog (commit 8f1d34b, FM-CLICKS.md):
1 = click filter "phase impulses", 2 = 6 MHz channel filter, 4 = steady black.  Their claim, +2.2 to
3.1 dB on weak clips, was measured on their own recordings (20 MHz, four antennas).  This repeats the
measurement on ours (demod/data/), the way their 10 MHz test did it: a clean recording is made weak by
adding noise, and each setting is compared with its own clean decode, so only the damage noise does is
counted.

Noise: complex Gaussian, band-limited like our captures.  The cvbs_snap recordings pass a sharp receive
filter (flat to ~5.1 MHz, below -60 dB from 5.4 MHz; see README.md here), so `--noise band` (the default)
cuts the added noise the same way; `--noise white` fills the whole 15.36 MHz instead, which is closer to a
receiver with a wider channel.  CNR = carrier power of the clip / power of the added noise.

Per decode, against the same setting's clean decode, on the rows both wrote:
  rmse   — RMS luma error in IRE (255 = 100 IRE),
  sparks — share of pixels more than 40 IRE off,
  good   — rows of the clean decode that the noisy one wrote with a row RMS error under 5 IRE (fraction).
A row the gate drops counts as not good, so a filter cannot win by dropping lines.

Gain of a setting: the CNR at which its `good` falls to 0.5 and to 0.9, against that of the old decoder
(opts 0), averaged over seeds.  Positive = it survives more noise.

usage: python docs/reports/fm-clicks/click_gain.py [--seeds 6] [--noise band|white] [--quick]
Needs numpy and a C compiler (cc / gcc / clang, or `python -m ziglang cc`).  Host only; nothing touches a device.
"""
from __future__ import annotations

import argparse
import ctypes
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
SNAP = os.path.join(REPO, "demod", "cvbs_snap")
DATA = os.path.join(REPO, "demod", "data")
W = 640
FS = 15.36e6
LANE_MRC = 2
SETTINGS = [(0, "old (clamp only)"), (1, "phase impulses"), (2, "channel filter"),
            (3, "impulses + channel"), (4, "steady black"), (7, "all three")]
CLIPS = [("s8_1.iq", 2, 0), ("s8_6.iq", 2, 0), ("t_a0c.iq", 4, LANE_MRC)]


def build_lib(tmp):
    src = [os.path.join(HERE, "snap_shim.c"), os.path.join(SNAP, "cvbs_snap.c")]
    out = os.path.join(tmp, "libsnap.so")
    for cc in (["cc"], ["gcc"], ["clang"], [sys.executable, "-m", "ziglang", "cc"]):
        if cc[0] != sys.executable and not shutil.which(cc[0]):
            continue
        r = subprocess.run(cc + ["-O2", "-shared", "-fPIC", "-I", SNAP, "-o", out] + src,
                           capture_output=True, text=True)
        if r.returncode == 0:
            lib = ctypes.CDLL(out)
            lib.shim_new.restype = ctypes.c_void_p
            lib.shim_new.argtypes = [ctypes.c_uint32]
            lib.shim_free.argtypes = [ctypes.c_void_p]
            lib.shim_decode.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,
                                        ctypes.c_uint32, ctypes.c_uint32]
            for fn in ("shim_luma", "shim_row_seq"):
                getattr(lib, fn).restype = ctypes.c_void_p
                getattr(lib, fn).argtypes = [ctypes.c_void_p]
            for fn in ("shim_seq", "shim_out_h", "shim_clicks_pm", "shim_rejected"):
                getattr(lib, fn).restype = ctypes.c_uint32
                getattr(lib, fn).argtypes = [ctypes.c_void_p]
            return lib
    raise SystemExit("no C compiler could build cvbs_snap.c")


def decode(lib, iq, stride, lane, opts):
    """One fresh decoder, one snapshot: (luma rows, written mask, clicks per mille, rejected)."""
    st = lib.shim_new(opts)
    try:
        buf = np.ascontiguousarray(iq, dtype=np.int16)
        lib.shim_decode(st, buf.ctypes.data, buf.size // stride, stride, lane, 15360000)
        h = lib.shim_out_h(st)
        luma = np.ctypeslib.as_array(ctypes.cast(lib.shim_luma(st), ctypes.POINTER(ctypes.c_uint8)),
                                     shape=(h * W,)).reshape(h, W).astype(np.float64)
        seq = np.ctypeslib.as_array(ctypes.cast(lib.shim_row_seq(st), ctypes.POINTER(ctypes.c_uint32)),
                                    shape=(h,))
        written = seq == lib.shim_seq(st)
        return luma.copy(), written.copy(), int(lib.shim_clicks_pm(st)), int(lib.shim_rejected(st))
    finally:
        lib.shim_free(st)


def band_mask(n, kind):
    if kind == "white":
        return np.ones(n)
    f = np.abs(np.fft.fftfreq(n, 1.0 / FS))
    # flat to 5.1 MHz, raised-cosine to zero at 5.45 MHz: the edge of the captures' receive filter
    m = np.where(f <= 5.1e6, 1.0, 0.0)
    edge = (f > 5.1e6) & (f < 5.45e6)
    m[edge] = 0.5 * (1.0 + np.cos(np.pi * (f[edge] - 5.1e6) / 0.35e6))
    return m


def noise(rng, n, mask):
    z = (rng.standard_normal(n) + 1j * rng.standard_normal(n))
    z = np.fft.ifft(np.fft.fft(z) * mask)
    return z / np.sqrt(np.mean(np.abs(z) ** 2))      # unit power


def add_noise(iq, stride, cnr_db, rng, mask):
    out = iq.astype(np.float64).copy()
    lanes = 1 if stride == 2 else 2
    for ln in range(lanes):
        z = out[2 * ln::stride] + 1j * out[2 * ln + 1::stride]
        pc = np.mean(np.abs(z - z.mean()) ** 2)
        w = noise(rng, z.size, mask[: z.size] if mask.size == z.size else band_mask(z.size, "band"))
        z = z + w * np.sqrt(pc / 10 ** (cnr_db / 10.0))
        out[2 * ln::stride] = z.real
        out[2 * ln + 1::stride] = z.imag
    return np.clip(np.rint(out), -2047, 2047).astype(np.int16)   # the receiver's 12-bit range


def score(ref, ref_rows, luma, rows):
    if rows.shape != ref_rows.shape:          # the noisy decode took the field for PAL: a lost picture
        return dict(rmse=np.nan, sparks=np.nan, good=0.0, lines=0)
    both = ref_rows & rows
    if not both.any():
        return dict(rmse=np.nan, sparks=np.nan, good=0.0, lines=0)
    e = (luma[both] - ref[both]) / 2.55
    row_rmse = np.sqrt(np.mean(e ** 2, axis=1))
    return dict(rmse=float(np.sqrt(np.mean(e ** 2))), sparks=float(np.mean(np.abs(e) > 40.0)),
                good=float(np.sum(row_rmse < 5.0)) / float(ref_rows.sum()), lines=int(rows.sum()))


def crossing(cnrs, vals, level):
    """CNR (dB) where vals, rising with CNR, first reach `level` (linear interpolation from the weak end)."""
    order = np.argsort(cnrs)
    c, v = np.asarray(cnrs)[order], np.asarray(vals)[order]
    for i in range(1, len(c)):
        if v[i - 1] < level <= v[i]:
            return c[i - 1] + (level - v[i - 1]) * (c[i] - c[i - 1]) / (v[i] - v[i - 1])
    return np.nan


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--seeds", type=int, default=6)
    ap.add_argument("--noise", choices=["band", "white"], default="band")
    ap.add_argument("--quick", action="store_true", help="1 dB steps, 2 seeds")
    ap.add_argument("--lo", type=float, default=2.0)
    ap.add_argument("--hi", type=float, default=16.0)
    args = ap.parse_args(argv)
    step = 1.0 if args.quick else 0.5
    seeds = 2 if args.quick else args.seeds
    cnrs = np.arange(args.lo, args.hi + 1e-9, step)
    with tempfile.TemporaryDirectory() as tmp:
        lib = build_lib(tmp)
        print("noise: %s, CNR %.1f..%.1f dB step %.1f, %d seeds" % (args.noise, cnrs[0], cnrs[-1], step, seeds))
        print("%-10s %-20s %7s %7s | %s" % ("clip", "setting", "CNR@.5", "CNR@.9",
                                           "at the old decoder's CNR@.5: good / rmse IRE / sparks %% / lines / clicks pm"))
        summary = {}
        for name, stride, lane in CLIPS:
            iq = np.fromfile(os.path.join(DATA, name), dtype="<i2")
            n = iq.size // stride
            mask = band_mask(n, args.noise)
            res = {}
            for opts, label in SETTINGS:
                ref, ref_rows, _, _ = decode(lib, iq, stride, lane, opts)
                curves = {k: np.zeros((seeds, len(cnrs))) for k in ("good", "rmse", "sparks", "lines", "clicks")}
                for s in range(seeds):
                    for j, c in enumerate(cnrs):
                        # the same noise for every setting: seed by clip, seed index and CNR step
                        rng = np.random.default_rng([s, j, sum(map(ord, name))])
                        luma, rows, clk, _ = decode(lib, add_noise(iq, stride, c, rng, mask), stride, lane, opts)
                        sc = score(ref, ref_rows, luma, rows)
                        sc["clicks"] = clk
                        for k in curves:
                            curves[k][s, j] = sc[k]
                res[opts] = (label, {k: np.nanmean(v, axis=0) for k, v in curves.items()})
            c50_old = crossing(cnrs, res[0][1]["good"], 0.5)
            j50 = int(np.argmin(np.abs(cnrs - c50_old))) if np.isfinite(c50_old) else len(cnrs) // 2
            for opts, (label, cur) in res.items():
                c50, c90 = crossing(cnrs, cur["good"], 0.5), crossing(cnrs, cur["good"], 0.9)
                summary.setdefault(opts, []).append((c50_old - c50, crossing(cnrs, res[0][1]["good"], 0.9) - c90))
                print("%-10s %-20s %7.2f %7.2f | %.2f / %.2f / %.2f / %.0f / %.1f" % (
                    name, label, c50, c90, cur["good"][j50], cur["rmse"][j50], 100 * cur["sparks"][j50],
                    cur["lines"][j50], cur["clicks"][j50]))
        print("\ngain against the old decoder, dB (positive = survives more noise), per clip at good=0.5 | 0.9:")
        for opts, label in SETTINGS[1:]:
            g = summary[opts]
            print("  %-20s %s" % (label, "   ".join("%+.2f | %+.2f" % x for x in g)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
