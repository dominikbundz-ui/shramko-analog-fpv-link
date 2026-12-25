#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
lk_fastboot_recon.py — Phase O1, READ-ONLY observation of the Sparrow2 Little Kernel (LK) fastboot.

Purpose (see ../../docs/open-ofdm/60-unlock-hd-research-plan.md, "Research action #1"): the make-or-break
question for unlocking *other* HD video systems on Goggles 3 is whether the Sparrow2 radio's LK fastboot
path enforces an image signature, or accepts arbitrary images at this access level. This tool answers the
FIRST, read-only half of that question: it reads LK's own reported variables (secure/unlock flags,
versions, product) WITHOUT sending a single byte that changes the radio.

READ-ONLY, BY DESIGN:
  * It runs ONLY `fastboot getvar ...` (and `fastboot devices`) — the fixed plan in READ_ONLY_PLAN below.
  * A hard guard refuses any mutating verb: flash, erase, boot, continue, reboot, oem, stage, set_active,
    flashing, update, format, ... There is deliberately no code path that writes to the radio.
  * It does NOT bring the radio into LK fastboot. Entering LK is a radio-state change done externally by
    the proven OpenDJI bring-up (BootROM -> LK, RAM-only, reboot-reversible). This tool assumes the radio
    is ALREADY in LK fastboot and only reads from it.

WHAT THIS TOOL DOES NOT DO (on purpose):
  * The accept/reject SIGNATURE PROBE — flashing a trivially-altered, fully-backed-up, non-critical staged
    image to see whether LK accepts it — is a device-WRITE and lives in a SEPARATE tool that must take an
    off-device backup + SHA-256 + a tested restore first and print its rollback plan (AGENTS.md). It is not
    here and must never be added here.

Device/USB caveat: two DJI devices can share one USB VID:PID. Select the radio explicitly by its fastboot
serial (from `fastboot devices`); this tool refuses to "use the first device". In LK the radio typically
enumerates under VID 2ca3 — confirm the serial you pass is the unit you mean.

Usage:
  python -X utf8 -I tools/recon/lk_fastboot_recon.py --dry-run                 # print the plan, run nothing
  python -X utf8 -I tools/recon/lk_fastboot_recon.py --serial <FASTBOOT_SERIAL> --out /u/DJI/lk-out
  python -X utf8 -I tools/recon/lk_fastboot_recon.py --fastboot /path/to/fastboot --serial <S>

Output is written locally for you to review before sharing; strip any serials before attaching it.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import time

# Fixed, read-only plan. (key, human description, fastboot args as a single string — all `getvar` reads).
# Every entry only reads LK state. Do not add anything that changes the radio.
READ_ONLY_PLAN = [
    ("all",                 "dump every variable LK will report",          "getvar all"),
    ("product",             "LK product string (identity check)",          "getvar product"),
    ("secure",              "signature enforcement flag (yes/no)",         "getvar secure"),
    ("unlocked",            "bootloader unlock state",                     "getvar unlocked"),
    ("version",             "fastboot protocol version",                   "getvar version"),
    ("version_bootloader",  "LK / bootloader version",                     "getvar version-bootloader"),
    ("max_download_size",   "max image LK will accept into RAM",           "getvar max-download-size"),
    ("hw_revision",         "hardware revision, if reported",              "getvar hw-revision"),
    ("serialno",            "radio serial (identity; strip before sharing)","getvar serialno"),
]

# The ONLY fastboot verbs this tool may run. Both read; neither changes the radio.
ALLOWED_FIRST_TOKENS = {"getvar", "devices"}

# Verbs that change the radio — named explicitly so the guard's intent is auditable. Any of these, or
# anything not in ALLOWED_FIRST_TOKENS, is refused.
FORBIDDEN_FIRST_TOKENS = {
    "flash", "erase", "boot", "continue", "reboot", "reboot-bootloader", "oem", "stage",
    "set_active", "flashing", "update", "format", "download", "powerdown", "get_staged",
}


def _guard(cmd: str) -> None:
    """Refuse anything that is not an explicitly-allowed read-only fastboot verb."""
    parts = cmd.strip().split()
    if not parts:
        raise SystemExit("refusing empty fastboot command")
    first = parts[0]
    if first in FORBIDDEN_FIRST_TOKENS or first not in ALLOWED_FIRST_TOKENS:
        raise SystemExit(f"refusing non-read-only fastboot command: {cmd!r}")


def run_fastboot(fastboot: str, serial: str | None, cmd: str, timeout: int = 30) -> str:
    _guard(cmd)
    argv = [fastboot]
    if serial:
        argv += ["-s", serial]
    argv += cmd.split()
    try:
        res = subprocess.run(argv, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return "[timeout]"
    except FileNotFoundError:
        raise SystemExit(f"fastboot not found: {fastboot}")
    # fastboot prints getvar results on stderr; capture both.
    return (res.stdout or "") + (res.stderr or "")


def list_devices(fastboot: str) -> str:
    return run_fastboot(fastboot, None, "devices")


def serial_present(devices_out: str, serial: str) -> bool:
    """Exact match of a fastboot serial against `fastboot devices` output.

    `fastboot devices` prints one device per line as `<serial>\\t<state>`. We match the
    first whitespace-delimited field exactly — never a substring of the whole blob, so a
    serial that merely occurs inside a longer one cannot pass (two DJI units can share a
    VID:PID, so this disambiguation is the whole point of requiring --serial).
    """
    for line in devices_out.splitlines():
        line = line.strip()
        if not line:
            continue
        if line.split()[0] == serial:
            return True
    return False


def read_product(fastboot: str, serial: str) -> str:
    """Read `getvar product` and return the reported value (read-only)."""
    out = run_fastboot(fastboot, serial, "getvar product")
    for line in out.splitlines():
        if "product:" in line.lower():
            return line.split(":", 1)[1].strip()
    return out.strip()


def summarize(collected: dict) -> dict:
    """A read-only hint for a human, not a conclusion. Flags what the signature question needs."""
    blob = "\n".join(collected.values()).lower()
    secure = None
    for line in blob.splitlines():
        if "secure:" in line:
            secure = line.split("secure:", 1)[1].strip()
    hints = {
        "secure_flag_seen": secure,
        "mentions_unlock": any(w in blob for w in ("unlocked:", "unlock", "lock state")),
        "note": ("`secure: no` / `unlocked: yes` would be strong evidence that LK does not enforce an image "
                 "signature at this access level (World A in the research plan) — but it is only a hint. The "
                 "DEFINITIVE test is the accept/reject probe, which is a device WRITE and is NOT part of this "
                 "tool. Do that only with an off-device backup, SHA-256 and a tested restore in hand, never "
                 "against bootarea/cali/env/NVRAM. See docs/open-ofdm/60-unlock-hd-research-plan.md."),
    }
    return hints


def main() -> int:
    ap = argparse.ArgumentParser(description="Read-only Sparrow2 LK-fastboot observation (Phase O1).")
    ap.add_argument("--serial", help="fastboot serial of the radio in LK (from `fastboot devices`).")
    ap.add_argument("--fastboot", default="fastboot", help="path to fastboot (default: fastboot on PATH).")
    ap.add_argument("--out", default="lk-out", help="output directory (gitignored; kept out of git).")
    ap.add_argument("--dry-run", action="store_true", help="print the plan and exit; touch no device.")
    ap.add_argument("--expect-product", default="",
                    help="require `getvar product` to contain this substring (case-insensitive) before reading "
                         "further — verified model identity, per AGENTS.md. Pass what the radio's LK reports.")
    ap.add_argument("--force-model", action="store_true",
                    help="skip the product-identity gate (only for your own unit, when you know the serial is right).")
    args = ap.parse_args()

    print("Read-only LK-fastboot plan (no writes to the radio):")
    for key, desc, cmd in READ_ONLY_PLAN:
        _guard(cmd)
        print(f"  - {key:20s} {desc}\n        $ fastboot getvar ...  ({cmd})")

    if args.dry_run:
        print("\n--dry-run: plan validated as read-only, nothing was run.")
        return 0

    if not args.serial:
        raise SystemExit(
            "a real run needs --serial (get it from `fastboot devices` once the radio is in LK fastboot via "
            "the OpenDJI bring-up). This tool will not pick a device for you."
        )
    fastboot = shutil.which(args.fastboot) or args.fastboot

    devices = list_devices(fastboot)
    if not serial_present(devices, args.serial):
        raise SystemExit(
            f"serial {args.serial!r} not in `fastboot devices` output:\n{devices}\n"
            "Confirm the radio is in LK fastboot and the serial is correct (two DJI units can share a VID:PID)."
        )

    # Verified model identity before reading further (AGENTS.md hard rule). getvar is read-only.
    product = read_product(fastboot, args.serial)
    print(f"LK product: {product!r}")
    if not args.force_model:
        if not args.expect_product:
            raise SystemExit(
                "refusing to read an unverified device: pass --expect-product <substr> matching the LK product "
                f"shown above ({product!r}), or --force-model for your own unit. This prevents dumping the wrong "
                "DJI device when two share a VID:PID."
            )
        if args.expect_product.lower() not in product.lower():
            raise SystemExit(
                f"product {product!r} does not contain --expect-product {args.expect_product!r}. Refusing. "
                "Use --force-model only if you are certain this serial is the right unit."
            )

    os.makedirs(args.out, exist_ok=True)
    collected: dict = {}
    for key, desc, cmd in READ_ONLY_PLAN:
        out = run_fastboot(fastboot, args.serial, cmd)
        collected[key] = out
        with open(os.path.join(args.out, f"{key}.txt"), "w", encoding="utf-8") as fh:
            fh.write(f"# {desc}\n# $ fastboot -s <serial> {cmd}\n\n{out}")
        print(f"[{key}] done")

    report = {"when": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "hints": summarize(collected)}
    with open(os.path.join(args.out, "summary.json"), "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=2)
    print("\nSummary:", json.dumps(report["hints"], indent=2))
    print(f"\nWrote read-only output to {args.out}/ — review and strip serials before sharing.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
