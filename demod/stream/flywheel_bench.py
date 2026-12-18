#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""flywheel_bench.py -- bad fields / lines of the streaming decoder (cvbs_stream.c), before and after a change of its
decoder bits, on synthetic signals with ground truth and on the recordings in demod/data.

The scoring follows the method of tinkerglass-mod-analog SYNC.md (commit 8f1d34b, "How it was measured"): a line is
bad when its start is more than 8 samples off the true line grid or it is drawn in the wrong row; a field is bad with
more than 10 bad lines. Lines next to a hole in the stream are not scored (the generator marks them "excused").

Synthetic (demod/synth/gen_iq.py, exact truth): every decoded line is matched to the true line whose 0H is nearest in
sample_index; "wrong row" = the true line is not an active row, or another (field, row); "off" = its 0H is more than 8
samples from the truth, after removing the decoder's constant edge bias (median over the clean scenario).

Recordings (demod/data, no truth): each is ~10.9 ms (~172 lines), less than one 262.5-line NTSC field, so no field can
be counted, only lines. The grid is fitted from the falling sync edges of the file's own discriminator (an
independent slicer here, not the decoder), a straight line in line number (the camera's crystal), refitted without
the outliers. Wrong row = the line's (row - grid line) differs from the most common value in its field.

  python -X utf8 -I demod/stream/flywheel_bench.py [--quick] [--out results.json]

Needs numpy and a C compiler ($CC, cc, gcc, clang, or python -m ziglang cc).
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SYNTH = os.path.join(ROOT, "demod", "synth", "gen_iq.py")
DATA = os.path.join(ROOT, "demod", "data")
OFF_SAMPLES = 8          # SYNC.md: "more than 8 samples (about 6 pixels) off the grid" (at 15.36 MS/s)
BAD_LINES_FIELD = 10     # SYNC.md: "a field is bad with more than 10 bad lines"

# configurations compared: the decoder bits (cvbs_stream_r7)
CONFIGS = [
    ("v0.3.1 (dec7=64 GAPW)", 0x40),
    ("v0.3.1 clean bits (0x7f)", 0x7f),
    ("+ TGFLY (0x80|0x40)", 0xC0),
]

# synthetic scenarios: NTSC, single lane, 15.36 MS/s, a camera 20 ppm off. Args of gen_iq.py.
SCENARIOS = [
    ("clean", ["--cn-a", "25"]),
    ("weak C/N 9 dB + clicks", ["--cn-a", "9", "--clicks", "2000"]),
    ("deep fades 20 dB", ["--cn-a", "14", "--fades", "3", "--fade-depth", "20"]),
    ("dropouts (scan 0.12 s: 48 ms dead)", ["--cn-a", "16", "--scan", "--scan-period", "0.12"]),
    ("stream holes x20", ["--cn-a", "16", "--holes", "20"]),
    ("edge of range", ["--cn-a", "7", "--clicks", "800", "--fades", "2", "--fade-depth", "12"]),
    ("5 transmitter restarts", ["--cn-a", "12", "--clicks", "200", "RESTARTS=5"]),
]


def compiler():
    for c in ([os.environ["CC"]] if os.environ.get("CC") else []) + ["cc", "gcc", "clang"]:
        if shutil.which(c):
            return [c]
    return [sys.executable, "-m", "ziglang", "cc"]


def build(tmp):
    exe = os.path.join(tmp, "cvs_replay")
    subprocess.run(compiler() + ["-std=c99", "-O2", "-I", HERE, "-o", exe, os.path.join(HERE, "cvs_replay.c"),
                                 os.path.join(HERE, "cvbs_stream.c"), "-lm"], check=True)
    return exe


def to_codes(d):
    """discriminator (rad/sample) to the stream's int8 codes, 127 codes = pi"""
    return np.clip(np.round(d * 127.0 / np.pi), -127, 127).astype(np.int8)


def disc(z):
    return np.angle(z[1:] * np.conj(z[:-1]))


def read_iq(path, layout, lane):
    v = np.fromfile(path, dtype="<i2").astype(np.float64)
    if layout == "single":
        v = v.reshape(-1, 2)
        return disc(v[:, 0] + 1j * v[:, 1])
    v = v.reshape(-1, 4)
    a = v[:, 0] + 1j * v[:, 1]
    b = v[:, 2] + 1j * v[:, 3]
    if lane == "mrc":
        return np.angle(a[1:] * np.conj(a[:-1]) + b[1:] * np.conj(b[:-1]))
    return disc(a if lane == 0 else b)


def replay(exe, d, fs, bits, tmp, gaps=None, chunk=4096):
    ph = os.path.join(tmp, "in.ph")
    to_codes(d).tofile(ph)
    args = [exe, ph, str(int(fs)), str(bits), str(chunk)]
    if gaps:
        g = os.path.join(tmp, "gaps.txt")
        with open(g, "w") as f:
            for at, ln in gaps:
                f.write(f"{at} {ln}\n")
        args.append(g)
    out = subprocess.run(args, check=True, capture_output=True, text=True).stdout
    lines, stats = [], {}
    for ln in out.splitlines():
        p = ln.split()
        if p[0] == "L":
            lines.append((int(p[1]), int(p[2]), int(p[3]), int(p[4])))
        elif p[0] == "S":
            stats.update(kv.split("=") for kv in p[1:])
    return np.array(lines, dtype=np.int64).reshape(-1, 4), stats


# ---------------- synthetic ----------------
def gen(tmp, name, extra, duration, seed):
    """one gen_iq.py file; with RESTARTS=n in extra, n + 1 segments with another line phase each, back to back with
    no hole (the camera or transmitter restarted: a new time base at an unchanged sample_index)"""
    out = os.path.join(tmp, name + ".iq")
    nr = [int(x.split("=")[1]) for x in extra if x.startswith("RESTARTS=")]
    extra = [x for x in extra if not x.startswith("RESTARTS=")]
    if not nr:
        subprocess.run([sys.executable, "-I", SYNTH, out, "--duration", str(duration), "--seed", str(seed),
                        "--ppm", "20"] + extra, check=True)
        with open(out + ".json") as f:
            return out, json.load(f)
    n = nr[0] + 1
    parts, tr = [], None
    rng = np.random.default_rng(seed)
    for i in range(n):
        o = os.path.join(tmp, f"{name}_{i}.iq")
        subprocess.run([sys.executable, "-I", SYNTH, o, "--duration", str(duration / n), "--seed", str(seed + i),
                        "--ppm", str(round(float(rng.uniform(-20, 20)), 1)),
                        "--start-line", str(round(float(rng.uniform(0, 525)), 3))] + extra, check=True)
        with open(o + ".json") as f:
            t = json.load(f)
        off = sum(len(p) for p in parts)
        d = np.fromfile(o, dtype="<i2")
        parts.append(d)
        os.remove(o)
        L = t["runs"][0]["fs"] / t["line_rate_hz"]
        for ln in t["lines"]:
            ln[0] += off / 2
            ln[2] += 100000 * i                    # fields of different segments never share a number
            if i > 0 and ln[0] - off / 2 < 2 * L:  # the first lines of a new time base: the change itself
                ln[7] = 1
        if tr is None:
            tr = t
        else:
            tr["lines"] += t["lines"]
    np.concatenate(parts).tofile(out)
    return out, tr


def truth_arrays(tr):
    t = np.array(tr["lines"], dtype=np.float64)
    holes = sorted((h["at_sample"], h["dropped_samples"]) for h in tr["holes"])
    p = t[:, 0]
    shift = np.zeros_like(p)
    for at, ln in holes:
        shift += np.where(p >= at, ln, 0)
    # on the discriminator index the 0H is at sync_0h_sample - 0.5 (gen_iq.py truth note)
    sidx = p - 0.5 + shift
    return dict(sidx=sidx, field_abs=t[:, 2].astype(int), field=t[:, 3].astype(int), row=t[:, 4].astype(int),
                excused=t[:, 7].astype(int)), holes


def score_synth(dec, T, L, bias):
    res = dict(lines=0, wrong_row=0, off=0, bad_fields=0, fields=0, delivered_ok=0, active_rows=0, err=[])
    act = (T["row"] >= 0) & (T["excused"] == 0)
    fa_all = np.unique(T["field_abs"][act])
    res["fields"] = int(len(fa_all))
    res["active_rows"] = int(act.sum())
    if len(dec) == 0:
        return res
    s = dec[:, 0].astype(np.float64)
    j = np.clip(np.searchsorted(T["sidx"], s), 1, len(T["sidx"]) - 1)
    j = np.where(np.abs(T["sidx"][j - 1] - s) < np.abs(T["sidx"][j] - s), j - 1, j)
    err = s - T["sidx"][j] - bias
    keep = (T["excused"][j] == 0) & (np.abs(err) < 0.5 * L)
    j, err, row, fld = j[keep], err[keep], dec[keep, 1], dec[keep, 2]
    wrong = (T["row"][j] < 0) | (T["row"][j] != row) | (T["field"][j] != fld)
    off = ~wrong & (np.abs(err) > OFF_SAMPLES)
    bad = wrong | off
    res["lines"] = int(len(j))
    res["wrong_row"] = int(wrong.sum())
    res["off"] = int(off.sum())
    res["delivered_ok"] = int((~bad).sum())
    res["err"] = err[~wrong].tolist()
    fa = T["field_abs"][j]
    for f in np.unique(fa):
        if int(bad[fa == f].sum()) > BAD_LINES_FIELD:
            res["bad_fields"] += 1
    return res


def run_synth(exe, tmp, duration, seed, quick):
    out = []
    scen = SCENARIOS[:2] if quick else SCENARIOS
    bias = None
    for name, extra in scen:
        path, tr = gen(tmp, "s", extra, duration, seed)
        T, holes = truth_arrays(tr)
        d = read_iq(path, "single", 0)
        fs = tr["runs"][0]["fs"]
        L = fs / tr["line_rate_hz"]
        row = dict(scenario=name, args=" ".join(extra), duration_s=duration, configs={})
        for cname, bits in CONFIGS:
            dec, st = replay(exe, d, fs, bits, tmp, gaps=holes)
            if bias is None:                   # the decoder's constant edge offset, from the clean run
                s = dec[:, 0].astype(np.float64)
                j = np.clip(np.searchsorted(T["sidx"], s), 1, len(T["sidx"]) - 1)
                j = np.where(np.abs(T["sidx"][j - 1] - s) < np.abs(T["sidx"][j] - s), j - 1, j)
                bias = float(np.median(s - T["sidx"][j]))
            r = score_synth(dec, T, L, bias)
            e = np.array(r.pop("err")) if r["lines"] else np.zeros(0)
            r["jitter_rms"] = round(float(np.sqrt(np.mean(e[np.abs(e) <= OFF_SAMPLES] ** 2))), 2) if len(e) else None
            r["stats"] = st
            row["configs"][cname] = r
        out.append(row)
        os.remove(path)
    return out, bias


# ---------------- recordings ----------------
RECORDINGS = [("s8_1.iq", "single", 0), ("s8_6.iq", "single", 0), ("s4_3.iq", "single", 0),
              ("t_a0c.iq", "pair", 0), ("t_a0c.iq", "pair", 1), ("t_a0c.iq", "pair", "mrc")]


def grid_edges(d, fs):
    """falling edges of 3.5-6.5 us sync pulses of the 1 us-averaged discriminator, sub-sample, and their grid fit"""
    W = int(round(fs * 1e-6))
    c = np.convolve(to_codes(d).astype(np.float64), np.ones(W) / W, mode="same")
    lo, med = np.percentile(c, 1.5), np.median(c)
    thr = lo + 0.5 * (med - lo) * 0.6
    b = c < thr
    fall = np.flatnonzero(~b[:-1] & b[1:]) + 1
    rise = np.flatnonzero(b[:-1] & ~b[1:]) + 1
    edges = []
    for f in fall:
        r = rise[np.searchsorted(rise, f):][:1]
        if len(r) and 3.5 * fs * 1e-6 <= r[0] - f <= 6.5 * fs * 1e-6:
            edges.append(f - 1 + (c[f - 1] - thr) / (c[f - 1] - c[f]))
    e = np.array(edges)
    L = fs / 15734.2657
    if len(e) < 20:
        return None
    for _ in range(4):                          # straight line in line number, refit without outliers
        n = np.round((e - e[0]) / L)
        A = np.vstack([n, np.ones_like(n)]).T
        sol, *_ = np.linalg.lstsq(A, e, rcond=None)
        res = e - A @ sol
        good = np.abs(res) < max(3.0, 4 * np.std(res))
        if good.all():
            break
        e = e[good]
    return dict(L=float(sol[0]), t0=float(sol[1]), n_edges=int(len(e)), resid_rms=float(np.std(res)))


def run_recordings(exe, tmp):
    out = []
    fs = 15.36e6
    for fn, layout, lane in RECORDINGS:
        d = read_iq(os.path.join(DATA, fn), layout, lane)
        g = grid_edges(d, fs)
        row = dict(file=fn, lane=str(lane), grid=g, configs={})
        for cname, bits in CONFIGS:
            dec, st = replay(exe, d, fs, bits, tmp)
            r = dict(lines=int(len(dec)), wrong_row=0, off=0, jitter_rms=None, stats=st)
            if g and len(dec):
                x = (dec[:, 0] - g["t0"]) / g["L"]
                n = np.round(x).astype(int)
                err = (x - n) * g["L"]
                off = np.abs(err) > OFF_SAMPLES
                k = dec[:, 1] - n + 1000 * dec[:, 2]
                vals, cnt = np.unique(k, return_counts=True)
                wrong = k != vals[np.argmax(cnt)]
                r["wrong_row"] = int(wrong.sum())
                r["off"] = int((off & ~wrong).sum())
                e = err[~wrong & ~off]
                r["jitter_rms"] = round(float(np.sqrt(np.mean((e - np.median(e)) ** 2))), 2) if len(e) else None
            row["configs"][cname] = r
        out.append(row)
    return out


def table(synth, rec):
    lines = ["### Synthetic (gen_iq.py, NTSC, 15.36 MS/s, 20 ppm camera; exact truth)", "",
             "| Scenario | Fields | Config | Bad fields | Lines drawn | Wrong row | Off > 8 samples | Jitter rms | Good lines / active rows |",
             "|---|---|---|---|---|---|---|---|---|"]
    for s in synth:
        for cname, r in s["configs"].items():
            lines.append(f"| {s['scenario']} | {r['fields']} | {cname} | **{r['bad_fields']}** | {r['lines']} | "
                         f"{r['wrong_row']} | {r['off']} | {r['jitter_rms']} | {r['delivered_ok']} / {r['active_rows']} |")
    lines += ["", "### Recordings in demod/data (each < 1 field: lines only)", "",
              "| File | Lane | Grid edges | Config | Lines drawn | Wrong row | Off > 8 samples | Jitter rms |",
              "|---|---|---|---|---|---|---|---|"]
    for s in rec:
        ge = s["grid"]["n_edges"] if s["grid"] else "no grid"
        for cname, r in s["configs"].items():
            lines.append(f"| {s['file']} | {s['lane']} | {ge} | {cname} | {r['lines']} | {r['wrong_row']} | "
                         f"{r['off']} | {r['jitter_rms']} |")
    return "\n".join(lines)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--quick", action="store_true", help="two synthetic scenarios, 0.25 s")
    ap.add_argument("--duration", type=float, default=0.55, help="seconds per synthetic scenario (33 fields)")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--out", default=None, help="write the results as JSON")
    a = ap.parse_args(argv)
    tmp = tempfile.mkdtemp(prefix="flywheel_bench_")
    try:
        exe = build(tmp)
        synth, bias = run_synth(exe, tmp, 0.25 if a.quick else a.duration, a.seed, a.quick)
        rec = run_recordings(exe, tmp)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print(table(synth, rec))
    print(f"\n(decoder edge bias removed: {bias:.2f} samples)")
    if a.out:
        with open(a.out, "w") as f:
            json.dump(dict(synthetic=synth, recordings=rec, bias=bias), f, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
