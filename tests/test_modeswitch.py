# -*- coding: utf-8 -*-
"""modeswitch: plans, guards and the journal for switching one Goggles 3 between Visor and Tinkerglass.

The tool never touches a device; these tests run it end to end on a temp journal.
"""

import importlib.util
import json
import os
import sys

import pytest

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location("modeswitch", os.path.join(REPO, "tools", "modeswitch", "modeswitch.py"))
ms = importlib.util.module_from_spec(spec)
sys.modules["modeswitch"] = ms  # dataclasses resolve annotations through sys.modules
spec.loader.exec_module(ms)


@pytest.fixture
def jpath(tmp_path):
    return str(tmp_path / "journal.json")


def run(jpath, *args):
    return ms.main(["--journal", jpath, *args])


def load(jpath):
    with open(jpath, encoding="utf-8") as f:
        return json.load(f)


def test_visor_to_tinkerglass_goes_through_stock():
    assert ms.route("visor", "tinkerglass") == [("visor", "stock"), ("stock", "tinkerglass")]
    ids = [st.id for _, st in ms.steps_for("visor", "tinkerglass")]
    assert ids.index("visor-remove") < ids.index("reflash-1") < ids.index("driver-tg") < ids.index("tg-install")
    assert ids.count("no-update") == 1 and ids[-1] == "no-update"


def test_every_step_cites_a_source_and_has_both_languages():
    for steps in ms.TRANSITIONS.values():
        for st in steps:
            assert st.source.startswith("https://")
            assert st.en and st.pl and st.en != st.pl


def test_only_visor_removal_spends_a_credit():
    spending = {st.id for steps in ms.TRANSITIONS.values() for st in steps if st.spends_credit}
    assert spending == {"visor-remove"}


def test_full_round_trip_counts_credits_and_ends_in_target(jpath, capsys):
    assert run(jpath, "init", "--state", "visor", "--fw", "01.00.1600") == 0
    assert run(jpath, "begin", "tinkerglass") == 0
    n = len(ms.steps_for("visor", "tinkerglass"))
    for _ in range(n):
        assert run(jpath, "done") == 0
    d = load(jpath)
    assert d["state"] == "tinkerglass" and d["target"] is None and d["credits_used"] == 1
    # and back: TG uninstall + reflash, then Visor (no credit spent on this way)
    assert run(jpath, "begin", "visor") == 0
    for _ in range(len(ms.steps_for("tinkerglass", "visor"))):
        run(jpath, "done")
    d = load(jpath)
    assert d["state"] == "visor" and d["credits_used"] == 1


def test_state_moves_after_each_leg_so_abort_is_honest(jpath):
    run(jpath, "init", "--state", "visor", "--fw", "01.00.1600")
    run(jpath, "begin", "tinkerglass")
    leg1 = sum(1 for leg, _ in ms.steps_for("visor", "tinkerglass") if leg == "stock")
    for _ in range(leg1):
        run(jpath, "done")
    d = load(jpath)
    assert d["state"] == "stock" and d["target"] == "tinkerglass" and d["step"] == 0
    assert run(jpath, "abort") == 0
    assert load(jpath)["state"] == "stock"


def test_refuses_1700_and_unknown_firmware(jpath, capsys):
    run(jpath, "init", "--state", "visor", "--fw", "01.00.1700")
    assert run(jpath, "plan", "tinkerglass") == 3
    assert "01.00.1700" in capsys.readouterr().err
    run(jpath, "init", "--state", "visor", "--fw", "01.00.1500", "--force")
    assert run(jpath, "begin", "tinkerglass") == 3


def test_no_credit_left_refuses_until_discord_approval(jpath, capsys):
    run(jpath, "init", "--state", "visor", "--fw", "01.00.1600", "--credits-used", "4")
    assert run(jpath, "plan", "tinkerglass") == 3
    assert "Discord" in capsys.readouterr().err
    # tinkerglass -> stock spends nothing, so it is allowed
    run(jpath, "init", "--state", "tinkerglass", "--fw", "01.00.1600", "--credits-used", "4", "--force")
    assert run(jpath, "plan", "stock") == 0
    run(jpath, "init", "--state", "visor", "--fw", "01.00.1600", "--credits-used", "4", "--discord-approved",
        "--force")
    assert run(jpath, "begin", "stock") == 0
    for _ in range(len(ms.steps_for("visor", "stock"))):
        run(jpath, "done")
    d = load(jpath)
    assert d["credits_used"] == 5 and d["discord_approved"] is False


def test_last_credit_warns(jpath, capsys):
    run(jpath, "init", "--state", "visor", "--fw", "01.00.1600", "--credits-used", "3")
    assert run(jpath, "plan", "tinkerglass") == 0
    assert "LAST Visor removal credit" in capsys.readouterr().out


def test_one_switch_at_a_time(jpath):
    run(jpath, "init", "--state", "stock", "--fw", "01.00.1600")
    assert run(jpath, "begin", "tinkerglass") == 0
    assert run(jpath, "begin", "visor") == 3


def test_init_does_not_overwrite_without_force(jpath):
    assert run(jpath, "init", "--state", "stock", "--fw", "01.00.1600") == 0
    assert run(jpath, "init", "--state", "visor", "--fw", "01.00.1600") == 2
    assert load(jpath)["state"] == "stock"


def test_driver_command_targets_interface_4_and_prints_only(capsys, jpath):
    assert ms.wdi_command("tinkerglass")[1:9] == ["--vid", "0x2CA3", "--pid", "0x0020", "--iid", "4", "--type", "0"]
    assert ms.wdi_command("dji")[8] == "1"  # libusb-win32
    assert run(jpath, "driver", "tinkerglass") == 0
    out = capsys.readouterr().out
    assert "printed only" in out and "2CA3 0020 04" in out


def test_driver_run_refused_off_windows(monkeypatch, jpath):
    monkeypatch.setattr(ms.platform, "system", lambda: "Linux")
    called = []
    monkeypatch.setattr(ms.subprocess, "call", lambda *a, **k: called.append(a) or 0)
    assert run(jpath, "driver", "dji", "--run") == 3
    assert called == []


def test_polish_output(jpath, capsys):
    run(jpath, "init", "--state", "stock", "--fw", "01.00.1600")
    assert ms.main(["--journal", jpath, "--lang", "pl", "plan", "tinkerglass"]) == 0
    assert "NIE jest domyślnie wybrany" in capsys.readouterr().out


def test_tool_has_no_device_access_code():
    src = open(os.path.join(REPO, "tools", "modeswitch", "modeswitch.py"), encoding="utf-8").read()
    for word in ("import usb", "adb ", "\"adb\"", "socket", "urllib", "requests"):
        assert word not in src
