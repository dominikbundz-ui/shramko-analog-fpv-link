# SPDX-License-Identifier: AGPL-3.0-or-later
"""Tests for the TGFLY line/field flywheel of the streaming decoder (demod/stream/cvbs_stream.c, decoder bit 0x80),
ported from tinkerglass-mod-analog 8f1d34b (see demod/stream/FLYWHEEL.md).

1. With TGFLY off, the decoder in demod/stream gives exactly the output of the v0.3.1 release decoder
   (release/v0.3.1/source/daemon_r13gw/stream/cvbs_stream.c): the port changes nothing the goggles run today.
2. With TGFLY on, the output does not depend on how the input is chunked (cvbs_stream.h contract).
3. With TGFLY on, a weak signal at the edge of range (synthetic, exact truth) has no bad field, where the v0.3.1
   decoder has many; a transmitter restart (a new line phase) is followed.
4. With TGFLY rev 2 (tinkerglass v0.9.0), a camera whose level swings within every field (AC coupling) gives a
   straight picture, where the 8f1d34b rules bend it.

Needs numpy and a C compiler ($CC, cc, gcc, clang or python -m ziglang cc); skipped without one.
Run: python -X utf8 -I -m pytest -q tests
"""
import atexit
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STREAM = os.path.join(ROOT, "demod", "stream")
RELEASE = os.path.join(ROOT, "release", "v0.3.1", "source", "daemon_r13gw", "stream")
sys.path.insert(0, STREAM)
import flywheel_bench as fb  # noqa: E402

try:
    import pytest
except ImportError:  # pragma: no cover
    pytest = None

_T = {}


def tmp():
    if "d" not in _T:
        _T["d"] = tempfile.mkdtemp(prefix="tgfly_")
        atexit.register(shutil.rmtree, _T["d"], ignore_errors=True)
    return _T["d"]


def _skip(msg):
    if pytest:
        pytest.skip(msg)
    raise RuntimeError(msg)


def exe(which):
    """cvs_replay linked with the decoder of demod/stream ("dev", TGFLY rev 2; "rev1": TGFLY with the 8f1d34b rules) or
    of release v0.3.1 ("rel")"""
    if which in _T:
        return _T[which]
    src = RELEASE if which == "rel" else STREAM
    defs = ["-DCVS_TG_REV=1"] if which == "rev1" else []
    out = os.path.join(tmp(), "replay_" + which)
    try:
        subprocess.run(fb.compiler() + ["-std=c99", "-O2"] + defs + ["-I", src, "-o", out, os.path.join(STREAM, "cvs_replay.c"),
                                        os.path.join(src, "cvbs_stream.c"), "-lm"],
                       check=True, capture_output=True)
    except (OSError, subprocess.CalledProcessError) as e:
        _skip(f"no C compiler for the decoder: {e}")
    _T[which] = out
    return out


def signal(name, extra, duration=0.3, seed=1):
    key = ("sig", name, seed)
    if key not in _T:
        path, tr = fb.gen(tmp(), name, extra, duration, seed)
        T, holes = fb.truth_arrays(tr)
        _T[key] = (fb.read_iq(path, "single", 0), T, holes, tr)
    return _T[key]


def run(which, d, bits, chunk=4096, holes=None):
    return fb.replay(exe(which), d, 15.36e6, bits, tmp(), gaps=holes, chunk=chunk)


def bad_fields(dec, T, tr):
    L = tr["runs"][0]["fs"] / tr["line_rate_hz"]
    return fb.score_synth(dec, T, L, 0.0, fb.replay.frac)


def test_off_is_the_release_decoder():
    d, _, holes, _ = signal("edge", ["--cn-a", "7", "--clicks", "800", "--fades", "2", "--fade-depth", "12"])
    for bits in (0x0, 0x40, 0x7F):
        a, _ = run("dev", d, bits, holes=holes)
        b, _ = run("rel", d, bits, holes=holes)
        assert len(a) > 1000
        assert np.array_equal(a, b), f"bits {bits:#x}: the development decoder differs from release v0.3.1"


def test_chunk_size_does_not_matter():
    d, _, holes, _ = signal("holes", ["--cn-a", "9", "--clicks", "1000", "--holes", "6", "--fades", "2"])
    ref, _ = run("dev", d, 0xC0, chunk=4096, holes=holes)
    assert len(ref) > 1000
    for chunk in (1, 97, 1000, 65536):
        out, _ = run("dev", d, 0xC0, chunk=chunk, holes=holes)
        assert np.array_equal(out, ref), f"chunk {chunk}"


def test_edge_of_range_has_no_bad_field():
    d, T, holes, tr = signal("edge", ["--cn-a", "7", "--clicks", "800", "--fades", "2", "--fade-depth", "12"])
    before = bad_fields(run("dev", d, 0x40, holes=holes)[0], T, tr)
    after = bad_fields(run("dev", d, 0xC0, holes=holes)[0], T, tr)
    assert before["bad_fields"] >= 5, before        # the scenario is hard for the v0.3.1 decoder
    assert after["bad_fields"] == 0, after
    assert after["wrong_row"] == 0


def test_transmitter_restart_is_followed():
    d, T, holes, tr = signal("restart", ["--cn-a", "14", "RESTARTS=2"], duration=0.3)
    dec, st = run("dev", d, 0xC0, holes=holes)
    r = bad_fields(dec, T, tr)
    assert int(st["tg_rephase"]) + int(st["hlocks"]) >= 3, st     # each new time base was taken
    assert r["bad_fields"] == 0, r
    assert r["delivered_ok"] > 0.8 * r["active_rows"], r


def test_level_sway_does_not_bend_the_picture():
    """TGFLY rev 2 (tinkerglass c48da07): an AC-coupled camera's level swings 0.85 sync heights per field; the line
    starts are timed from each line's own levels, so the picture stays straight where the slicer's crossing bends it"""
    d, T, holes, tr = signal("sway", ["--cn-a", "25", "--sway", "0.85"])
    old = bad_fields(run("rev1", d, 0xC0, holes=holes)[0], T, tr)
    dec, st = run("dev", d, 0xC0, holes=holes)
    new = bad_fields(dec, T, tr)
    assert old["sway"] > 5.0, old                    # the scenario bends the 8f1d34b flywheel
    assert new["sway"] < 0.3, new
    assert new["bad_fields"] == 0 and new["wrong_row"] == 0, new
    assert int(st["tg_own"]) > 0.9 * new["lines"], st


if __name__ == "__main__":
    for f in (test_off_is_the_release_decoder, test_chunk_size_does_not_matter, test_edge_of_range_has_no_bad_field,
              test_transmitter_restart_is_followed, test_level_sway_does_not_bend_the_picture):
        f()
        print("ok", f.__name__)
