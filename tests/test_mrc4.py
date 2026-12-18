# -*- coding: utf-8 -*-
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Issue #34 — four-antenna maximal ratio combining (demod/dsp/mrc4): build and run its C host tests.

- test_mrc4.c (ported from tinkerglass test/mrc4_test.c @ 8f1d34b): four antennas' 8-bit I/Q combined
  against one antenna's 16-bit phase byte; fails if four equal antennas gain < 5 dB (CNR 10-18) or < 4 dB
  (CNR 24), two equal + two off < 2.5 dB, 0/-3/-6/-10 dB < 2 dB, or one strong + three weak/off costs
  > 0.5 dB. The checksum of every combined phase byte must equal the upstream one (41dfa0ba): the port is
  bit-exact with view/mrc4.c.
- test_mrc4_phase_noise.c (ours): branches whose phase wanders against the reference are weighed down
  rather than fading the sum (the failure mode of pre-detection combining on our pair captures).
- The NEON (aarch64) build gives the same checksum, when aarch64-linux-gnu-gcc and qemu-aarch64 exist.

Run:  pytest -q tests/test_mrc4.py
"""

import os
import shutil
import subprocess

import pytest

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(REPO, "demod", "dsp", "mrc4")
UPSTREAM_CHECKSUM = "checksum 41dfa0ba"

CC = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")


def _build(tmp_path, name, main_c, cc=CC, extra=()):
    exe = str(tmp_path / name)
    cmd = [cc, "-O2", "-std=gnu11", "-Wall", "-Wextra", "-Werror", *extra, "-I", SRC, "-o", exe,
           os.path.join(SRC, main_c), os.path.join(SRC, "mrc4.c"), "-lm"]
    subprocess.run(cmd, check=True)
    return exe


@pytest.mark.skipif(CC is None, reason="no C compiler")
def test_mrc4_upstream_cases_and_bit_exact(tmp_path):
    exe = _build(tmp_path, "test_mrc4", "test_mrc4.c")
    r = subprocess.run([exe], capture_output=True, text=True, timeout=300)
    print(r.stdout)
    assert r.returncode == 0, r.stdout + r.stderr
    assert "mrc4: ok" in r.stdout
    assert UPSTREAM_CHECKSUM in r.stdout


@pytest.mark.skipif(CC is None, reason="no C compiler")
def test_mrc4_phase_noise_branches_do_not_hurt(tmp_path):
    exe = _build(tmp_path, "test_mrc4_phase_noise", "test_mrc4_phase_noise.c")
    r = subprocess.run([exe], capture_output=True, text=True, timeout=300)
    print(r.stdout)
    assert r.returncode == 0, r.stdout + r.stderr
    assert "mrc4 phase noise: ok" in r.stdout


A64_CC = shutil.which("aarch64-linux-gnu-gcc")
QEMU = shutil.which("qemu-aarch64")


@pytest.mark.skipif(not (A64_CC and QEMU), reason="needs aarch64-linux-gnu-gcc and qemu-aarch64")
def test_mrc4_neon_matches_scalar(tmp_path):
    exe = _build(tmp_path, "test_mrc4_a64", "test_mrc4.c", cc=A64_CC, extra=("-O3", "-static"))
    r = subprocess.run([QEMU, exe], capture_output=True, text=True, timeout=600)
    assert r.returncode == 0, r.stdout + r.stderr
    assert UPSTREAM_CHECKSUM in r.stdout
