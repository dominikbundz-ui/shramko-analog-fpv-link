# -*- coding: utf-8 -*-
"""tools/tgmods: the Visor + tinkerglass (no analog) planner, and the radio_claim C header's host test."""

import importlib.util
import os
import shutil
import subprocess
import sys

import pytest

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TG = os.path.join(REPO, "tools", "tgmods")
spec = importlib.util.spec_from_file_location("tgmods", os.path.join(TG, "tgmods.py"))
tg = importlib.util.module_from_spec(spec)
sys.modules["tgmods"] = tg  # dataclasses look the module up
spec.loader.exec_module(tg)


def mods():
    return tg.variants_for(tg.load(), "zv902", "1.0.1600")


def test_fw_ranges():
    assert tg.fw_matches("1.0.1600", "1.0.1600")
    assert not tg.fw_matches("1.0.1600", "1.0.1700")
    assert tg.fw_matches(">=1.0.1600", "1.0.1700")
    assert tg.fw_matches(">=1.0.900 <2.0.0", "1.0.900")
    assert not tg.fw_matches(">=1.0.900 <2.0.0", "2.0.0")
    assert tg.fw_matches("^0.3.0", "0.3.2") and not tg.fw_matches("^0.3.0", "0.4.0")
    assert tg.fw_matches("^1.0.0", "1.6.0") and not tg.fw_matches("^1.0.0", "2.0.0")


def test_classify_from_manifest_parts():
    radio = {"build": {"preload": False, "bins": ["x"], "images": ["hook.bin"]}, "summary": "", "capabilities": []}
    assert tg.classify(radio) >= {"runtime", "radio"} and tg.visor_level(tg.classify(radio)) == "C"
    ui = {"build": {"preload": True, "bins": [], "images": []}, "summary": "fonts", "capabilities": []}
    assert tg.visor_level(tg.classify(ui)) == "B"
    own = {"build": {"preload": False, "bins": ["a"], "images": []}, "summary": "backup", "capabilities": [],
           "requires": {"network": ">=0.3.0"}}
    assert tg.classify(own) == {"runtime", "wifi"} and tg.visor_level(tg.classify(own)) == "A"
    analog = {"build": {"preload": True, "bins": [], "images": []}, "summary": "Analog 5.8 GHz video", "capabilities": []}
    assert tg.visor_level(tg.classify(analog)) == "X"


def test_snapshot_levels_of_known_mods():
    by = {(m.id, m.repo.rsplit("/", 2)[-2]): m for m in mods()}
    assert by[("open_ofdm", "fpvdangy")].level == "C"          # HDZero-format receiver: radio + VIDEO0
    assert "select_aircraft" in by[("open_ofdm", "fpvdangy")].tags
    assert by[("analog", "tinkerglass-org")].level == "X"
    assert by[("twotoz_analog", "raven-analog")].level == "X"   # Raven: declares the radio in words, no image
    assert by[("osd_fonts", "tinkerglass-org")].level == "B"
    assert by[("airdrop", "quintin-online")].level == "A"


def test_plan_leaves_out_analog_keeps_hdzero_and_resolves_requires():
    p = tg.plan(mods())
    ids = {m.id for m in p.chosen}
    assert "open_ofdm" in ids
    assert not {"analog", "twotoz_analog", "crashtest", "template"} & ids
    assert len([m for m in p.chosen if m.id == "rc_bridge"]) == 1
    for m in p.chosen:   # every non-core requirement is in the set at a matching version
        for dep, rng in (m.manifest.get("requires") or {}).items():
            if not dep.startswith("core."):
                d = next(x for x in p.chosen if x.id == dep)
                assert tg.fw_matches(rng, d.version)
    why = {m.id: r for m, r in p.dropped}
    assert "requires network" in why["skermiebrotech_jellyfin"]   # asks ^0.3.0, the catalog has 0.4.0
    assert "--bundle=" in tg.tg_command(p)


def test_plan_prefer_picks_the_fork():
    want = "https://github.com/jamie2020/tinkerglass-mod-rc_bridge"
    p = tg.plan(mods(), prefer={"rc_bridge": want})
    assert [m.repo for m in p.chosen if m.id == "rc_bridge"] == [want]


def test_keep_analog_keeps_it():
    p = tg.plan(mods(), exclude_tags=frozenset())
    assert "analog" in {m.id for m in p.chosen}


def test_committed_matrix_matches_snapshot():
    doc = open(os.path.join(REPO, "docs", "port", "VISOR-PLUS-TINKERGLASS-MODS.md"), encoding="utf-8").read()
    gen = tg.matrix_md(mods(), "zv902", "1.0.1600", tg.DEFAULT_SNAPSHOT)
    assert gen in doc, "regenerate: python tools/tgmods/tgmods.py matrix"


@pytest.mark.skipif(shutil.which("cc") is None, reason="no C compiler")
def test_radio_claim_header(tmp_path):
    exe = tmp_path / "trc"
    src = os.path.join(TG, "radio_claim", "test_radio_claim.c")
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-o", str(exe), src], check=True)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
