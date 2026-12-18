# -*- coding: utf-8 -*-
"""The optional front-end filters of cvbs_snap / fm_ntsc (cvbs_snap_t.opts), adapted from
tinkerglass-mod-analog at commit 8f1d34b (FM-CLICKS.md): 1 phase impulses, 2 channel filter, 4 steady black.

- the filters themselves: an impulse is put back midway, a monotonic edge and lone spikes are left alone,
  the channel filter's taps and response are those of tinkerglass's view/iqlp.c;
- with the filters on, the numpy decoder still matches the C oracle on the real recordings;
- clean recordings: phase impulses changes nothing, and the 30.72 MS/s file ignores the channel filter.
The measured gains are in docs/reports/fm-clicks/README.md (click_gain.py), not asserted here.
"""

import importlib.util
import os
import subprocess
import sys

import numpy as np
import pytest

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(REPO, "demod", "data")
spec = importlib.util.spec_from_file_location("fm_ntsc", os.path.join(REPO, "demod", "fm_ntsc.py"))
fm = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fm)

T = float(fm._IMPULSE_T)


def test_impulse_put_back_midway():
    # phase ... 0, 0, +1.2, 0, 0 ...: steps 0, +1.2, -1.2, 0 -> the sample goes back to 0
    d = np.array([0.1, 0.1, 1.2, -1.2, 0.1, 0.1], dtype=np.float32)
    out, moved = fm._phase_impulses(d)
    assert moved == 1
    np.testing.assert_allclose(out, [0.1, 0.1, 0.0, 0.0, 0.1, 0.1], atol=1e-6)
    # the phase over the whole run is kept
    assert abs(float(out.sum()) - float(d.sum())) < 1e-5


def test_impulse_leaves_edges_and_small_steps():
    edge = np.array([0.0, 0.9, 0.9, 0.9, 0.0], dtype=np.float32)          # same sign: an edge, not an impulse
    small = np.array([0.0, T * 0.9, -T * 0.9, 0.0], dtype=np.float32)      # below the threshold
    for d in (edge, small):
        out, moved = fm._phase_impulses(d)
        assert moved == 0
        np.testing.assert_array_equal(out, d)


def test_impulse_wraps_like_the_phase():
    # a step near +pi followed by its return: the result stays inside (-pi, pi]
    d = np.array([3.0, -3.0, 3.0, -3.0], dtype=np.float32)
    out, _ = fm._phase_impulses(d)
    assert np.all(out <= np.float32(np.pi) + 1e-6) and np.all(out > -np.float32(np.pi) - 1e-6)


def test_channel_taps_are_tinkerglass():
    q15 = np.rint(fm._CH_TAPS * 32768).astype(int).tolist()
    assert q15 == [657, -2756, 5712, 25541, 5712, -2756, 657]
    k = np.arange(7) - 3
    h = lambda f: abs(np.sum(fm._CH_TAPS * np.exp(-2j * np.pi * f / 15.36e6 * k)))
    assert abs(h(0) - 1.0) < 1e-4
    assert h(3.0e6) > 0.99 and 0.89 < h(4.2e6) < 0.92 and 0.48 < h(6.0e6) < 0.52


def _decode(name, fmt, lane, fs_auto, opts):
    st = fm.SnapDecoder()
    st.opts = opts
    iq = fm._read_iq(os.path.join(DATA, name))
    stride = 4 if fmt == "pair" else 2
    st.decode_i16(iq, iq.size // stride, stride, lane if stride == 4 else 0, 0 if fs_auto else 15360000)
    return st


@pytest.mark.parametrize("name,fmt", [("s8_1.iq", "single"), ("s8_6.iq", "single")])
def test_impulses_change_nothing_on_clean(name, fmt):
    a, b = _decode(name, fmt, 0, False, 0), _decode(name, fmt, 0, False, fm.OPT_IMPULSES)
    assert b.impulses_pm == 0
    np.testing.assert_array_equal(a.luma, b.luma)


def test_channel_filter_off_at_30_72():
    # hinted 15.36 MS/s, found 30.72: the filter does not fit, so the decode is the one without it
    a = _decode("b5_0c.iq", "pair", fm.LANE_DIV, False, 0)
    b = _decode("b5_0c.iq", "pair", fm.LANE_DIV, False, fm.OPT_CHANFILT)
    assert b.fs == 30720000
    np.testing.assert_array_equal(a.luma, b.luma)


CASES = [("s8_1.iq", "single", 0, False), ("s8_6.iq", "single", 0, False), ("t_a0c.iq", "pair", 1, False),
         ("t_a0c.iq", "pair", fm.LANE_MRC, False), ("b5_0c.iq", "pair", fm.LANE_DIV, True)]


@pytest.fixture(scope="module")
def oracle(tmp_path_factory):
    build = tmp_path_factory.mktemp("click_oracle")
    exe = str(build / "decode_data")
    src = [os.path.join(REPO, "demod", "data", "decode_data.c"), os.path.join(REPO, "demod", "cvbs_snap", "cvbs_snap.c")]
    r = subprocess.run([sys.executable, "-m", "ziglang", "cc", "-O2", "-I", os.path.join(REPO, "demod", "cvbs_snap"),
                        "-o", exe] + src, capture_output=True, text=True, cwd=REPO)
    if r.returncode != 0:
        pytest.skip("C oracle build failed (ziglang not available): %s" % r.stderr.strip()[:200])
    if not os.path.exists(exe) and os.path.exists(exe + ".exe"):
        exe += ".exe"
    return exe, build


@pytest.mark.parametrize("opts", [fm.OPT_IMPULSES | fm.OPT_CHANFILT, fm.OPT_STEADY_BLACK, 7])
@pytest.mark.parametrize("case", CASES, ids=lambda c: "%s-%s" % (c[0], c[2]))
def test_numpy_matches_c_with_filters(oracle, case, opts):
    exe, build = oracle
    name, fmt, lane, fs_auto = case
    pgm = str(build / ("%s_%s_%d.pgm" % (name, lane, opts)))
    env = dict(os.environ, LANE={0: "0", 1: "1", fm.LANE_MRC: "mrc", fm.LANE_DIV: "div"}[lane], OPTS=str(opts))
    if fs_auto:
        env["FS_AUTO"] = "1"
    r = subprocess.run([exe, pgm, os.path.join(DATA, name), fmt], capture_output=True, text=True, env=env, cwd=REPO)
    assert r.returncode == 0, r.stderr
    c_lines = int(r.stdout.split("lines=")[1].split()[0])
    st = _decode(name, fmt, lane, fs_auto, opts)
    assert st.lines_written == c_lines
    with open(pgm, "rb") as fh:
        img = np.frombuffer(fh.read().split(b"\n", 3)[3], dtype=np.uint8).reshape(-1, 640)
    mse = float(np.mean((img.astype(float) - st.luma[: img.shape[0]].astype(float)) ** 2))
    assert mse == 0 or 10 * np.log10(255.0 ** 2 / mse) >= 30.0
