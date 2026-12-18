# -*- coding: utf-8 -*-
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Issue #33: build and run the fastgain.h host harness (demod/dsp/agc/test_fastgain.c).

fastgain.h is the fast, peak-driven gain loop ported from tinkerglass-mod-analog view/fastgain.h at commit
8f1d34b. The harness checks that it does not hunt (no change on a steady, rippling or fading signal once
settled; never back to the index it just left on a still signal), on all three index-to-level maps and at a
write delay of 2, 300 and 1000 ms. Skipped when no C compiler is on PATH.

Run:  pytest -q tests/test_fastgain.py
"""

import os
import shutil
import subprocess

import pytest

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(REPO, "demod", "dsp", "agc", "test_fastgain.c")


def _cc():
    for name in ("cc", "gcc", "clang"):
        path = shutil.which(name)
        if path:
            return path
    return None


@pytest.mark.skipif(_cc() is None, reason="no C compiler on PATH")
def test_fastgain_harness(tmp_path):
    exe = tmp_path / "test_fastgain"
    subprocess.run([_cc(), "-O2", "-std=c99", "-Wall", "-Wextra", "-Werror", "-o", str(exe), SRC, "-lm"],
                   check=True, capture_output=True, text=True)
    run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=300)
    assert run.returncode == 0, run.stdout[-4000:]
    assert run.stdout.rstrip().endswith("ok")
    assert "FAIL" not in run.stdout
