# -*- coding: utf-8 -*-
"""The LK-fastboot recon tool must only ever run read-only `getvar`/`devices`.

This guards the one thing that matters for device safety: the tool can never emit a
fastboot verb that writes to or reboots the radio.
"""

import importlib.util
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location(
    "lk_fastboot_recon", os.path.join(REPO, "tools", "recon", "lk_fastboot_recon.py")
)
lk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lk)


def test_every_planned_command_passes_guard_and_is_read_only():
    for _key, _desc, cmd in lk.READ_ONLY_PLAN:
        lk._guard(cmd)  # must not raise
        assert cmd.split()[0] in lk.ALLOWED_FIRST_TOKENS


def test_guard_rejects_writes_and_reboots():
    bad = [
        "flash cp.img cp_ofdm.bin",
        "erase cache",
        "reboot",
        "reboot-bootloader",
        "boot boot.img",
        "oem unlock",
        "continue",
        "set_active a",
        "download foo.bin",
        "",
    ]
    for cmd in bad:
        try:
            lk._guard(cmd)
        except SystemExit:
            continue
        raise AssertionError(f"guard accepted a non-read-only command: {cmd!r}")


def test_forbidden_and_allowed_sets_are_disjoint():
    assert lk.ALLOWED_FIRST_TOKENS.isdisjoint(lk.FORBIDDEN_FIRST_TOKENS)


if __name__ == "__main__":
    test_every_planned_command_passes_guard_and_is_read_only()
    test_guard_rejects_writes_and_reboots()
    test_forbidden_and_allowed_sets_are_disjoint()
    print("OK")
