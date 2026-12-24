# -*- coding: utf-8 -*-
"""Colour killer A/B of the live decoder (docs/reports/20-colour/burst-pair-killer.md).

Builds colour-live/tools/colour_bench/burst_ab.c against the live decoder twice, CVS_BURST_PAIR=0
(AnalG3N's killer, the default build) and CVS_BURST_PAIR=1 (tinkerglass-mod-analog's burst agreement of
consecutive lines), and CVS_BURST_PAIR=3 (as 1, plus tinkerglass v0.9.0's NTSC switch from the burst smoothed
over lines), and pins what the report claims:

  - no burst, only noise: mode 0 shows false colour on a large share of the rows, mode 1 on almost none;
  - a 0.4x-nominal burst with moderate noise: both keep colour on every row with the same hue;
  - the recorded s8_1 / s8_6 (demod/data): mode 1 keeps colour on >= 90 % of the rows, with the same
    reference jitter as mode 0 (its only loss is the re-acquisition at the replay loop seams);
  - mode 3 keeps mode 1's near-zero false colour, but brings back colour on weak bursts with noise and at the seams.

Host gcc only; skipped where there is none. Nothing here talks to a device.
"""

import os
import re
import shutil
import subprocess

import pytest

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
D = os.path.join(REPO, "colour-live", "source", "daemon_c1", "stream")
SRC = os.path.join(REPO, "colour-live", "tools", "colour_bench", "burst_ab.c")
KERNEL = os.path.join(REPO, "docs", "latency", "prior-art", "kernel")
DATA = os.path.join(REPO, "demod", "data")

pytestmark = pytest.mark.skipif(shutil.which("gcc") is None, reason="needs a host gcc")


@pytest.fixture(scope="module")
def ab(tmp_path_factory):
    out = tmp_path_factory.mktemp("burst_ab")
    bins = {}
    for m in (0, 1, 3):
        b = str(out / f"burst_ab_{m}")
        subprocess.run(["gcc", "-O2", "-std=gnu11", "-D_GNU_SOURCE", "-I" + D, "-I" + KERNEL,
                        f"-DCVS_BURST_PAIR={m}", "-o", b, SRC, os.path.join(D, "cvbs_stream.c"), "-lm"],
                       check=True, capture_output=True)
        bins[m] = b

    def run(mode, *args):
        r = subprocess.run([bins[mode], *args], check=True, capture_output=True, text=True).stdout
        res = {"colour": float(re.search(r"colour ([0-9.]+)", r).group(1))}
        m = re.search(r"hue max\|mean err\| ([0-9.]+) deg, per-row RMS ([0-9.]+)", r)
        if m:
            res["hue_max"], res["hue_rms"] = float(m.group(1)), float(m.group(2))
        m = re.search(r"ref jitter ([0-9.]+)", r)
        if m:
            res["ref_jitter"] = float(m.group(1))
        return res
    return run


@pytest.mark.parametrize("noise", ["12", "20"])
def test_noise_only_false_colour(ab, noise):
    args = ["--frames", "8", "--burst", "0", "--chroma", "0", "--noise", noise]
    assert ab(0, *args)["colour"] > 0.3          # AnalG3N's killer opens on noise (measured 0.44 / 0.79)
    assert ab(1, *args)["colour"] < 0.01         # tinkerglass's does not (measured 0.001 / 0.006)
    assert ab(3, *args)["colour"] < 0.02         # nor with the smoothed-burst switch (measured 0.001 / 0.010)


def test_weak_burst_same_hue(ab):
    args = ["--frames", "8", "--burst", "0.4", "--noise", "6"]
    a, b = ab(0, *args), ab(1, *args)
    assert a["colour"] > 0.99 and b["colour"] > 0.99
    assert a["hue_max"] < 1.0 and b["hue_max"] < 1.0
    assert abs(a["hue_rms"] - b["hue_rms"]) < 0.5   # same PLL reference in both


@pytest.mark.skipif(not os.path.exists(os.path.join(DATA, "s8_1.iq")), reason="needs demod/data")
@pytest.mark.parametrize("name", ["s8_1", "s8_6"])
def test_recordings(ab, name):
    args = ["--iq", os.path.join(DATA, name + ".iq"), "--loop", "20"]
    a, b = ab(0, *args), ab(1, *args)
    assert b["colour"] > 0.90 and a["colour"] > 0.95
    assert b["ref_jitter"] < 4.0 and abs(a["ref_jitter"] - b["ref_jitter"]) < 0.5


@pytest.mark.parametrize("burst,noise", [("0.25", "8"), ("0.4", "14")])
def test_smoothed_switch_weak_burst(ab, burst, noise):
    args = ["--frames", "8", "--burst", burst, "--noise", noise]
    a, b, c = ab(0, *args), ab(1, *args), ab(3, *args)
    assert b["colour"] < 0.8                     # the per-line vote leaves grey bands (measured 0.45 / 0.75)
    assert c["colour"] > 0.93                    # the smoothed burst keeps colour on (measured 0.954 / 1.000)
    assert c["hue_max"] < 2.5 and abs(a["hue_rms"] - c["hue_rms"]) < 1.0   # same PLL reference


def test_smoothed_switch_below_floor(ab):
    # 0.15x nominal is below tinkerglass's 0.2x plausibility floor: still grey in mode 3 (measured 0.015)
    assert ab(3, "--frames", "8", "--burst", "0.15", "--noise", "6")["colour"] < 0.05


@pytest.mark.skipif(not os.path.exists(os.path.join(DATA, "s8_1.iq")), reason="needs demod/data")
@pytest.mark.parametrize("name", ["s8_1", "s8_6"])
def test_recordings_mode3(ab, name):
    args = ["--iq", os.path.join(DATA, name + ".iq"), "--loop", "20"]
    a, c = ab(0, *args), ab(3, *args)
    assert c["colour"] > 0.97                    # measured 0.980 / 0.980, as mode 0
    assert abs(a["ref_jitter"] - c["ref_jitter"]) < 0.3
