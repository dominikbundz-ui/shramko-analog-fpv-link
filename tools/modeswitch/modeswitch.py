#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
modeswitch.py - keep Visor and Tinkerglass as two selectable modes of ONE pair of DJI Goggles 3.

Why this exists (docs/port/VISOR-AS-TINKERGLASS-MOD.md): Visor and Tinkerglass cannot be installed at the same
time. Tinkerglass refuses to install next to another mod framework (host/core/src/other-mods.ts), Visor refuses to
install next to other mods and reportedly closes ADB, and both take over the stock UI process and the Sparrow2 radio.
The only way to have both on one unit is to switch between them. Switching has traps that cost money or a working
unit: every Visor removal spends one of four credits, Visor needs a clean stock state (factory reset + official
firmware reinstalled), the two need different Windows USB drivers, and the goggles must stay on 01.00.1600
(Tinkerglass warns against 01.00.1700 since 24 Dec 2026). This tool plans each switch, walks you through it step by
step, records where you are and how many Visor credits are left, and refuses the unsafe moves.

NO DEVICE ACCESS, BY DESIGN:
  * It never talks to the goggles: no ADB, no USB, no DUML. You tell it the firmware version and the state.
  * The only thing it can run is the Windows USB driver change (libwdi's wdi-simple), and only with --run, on
    Windows, for the goggles' interface 4 (USB ID 2CA3 0020 04). Without --run it prints the command and the Zadig
    steps.
  * It never contacts Visor or Tinkerglass. Visor removal and installs are done by you on their sites.

Usage:
  python -X utf8 -I tools/modeswitch/modeswitch.py init --state visor --fw 01.00.1600 --credits-used 0
  python -X utf8 -I tools/modeswitch/modeswitch.py status
  python -X utf8 -I tools/modeswitch/modeswitch.py plan tinkerglass          # show the steps, change nothing
  python -X utf8 -I tools/modeswitch/modeswitch.py begin tinkerglass         # start a switch
  python -X utf8 -I tools/modeswitch/modeswitch.py done                      # mark the current step done
  python -X utf8 -I tools/modeswitch/modeswitch.py abort                     # stop a switch half way
  python -X utf8 -I tools/modeswitch/modeswitch.py driver tinkerglass [--run]
  add --lang pl for Polish, --journal <file> to keep the state elsewhere (default ~/.shramko-modeswitch.json)
"""

from __future__ import annotations

import argparse
import datetime as _dt
import json
import os
import platform
import shutil
import subprocess
import sys
from dataclasses import dataclass, field

JOURNAL_VERSION = 1
DEFAULT_JOURNAL = os.path.join(os.path.expanduser("~"), ".shramko-modeswitch.json")

STATES = ("stock", "visor", "tinkerglass")

# The only firmware both Visor and Tinkerglass are known to work on (Visor: vendor site and reviews;
# Tinkerglass: contract/firmware.json "supported"). 01.00.1700 is refused because Tinkerglass warns against it
# (commit 965db8e, 24 Dec 2026) and no source says Visor runs on it.
SUPPORTED_FW = "01.00.1600"
BLOCKED_FW = {"01.00.1700": "Tinkerglass warns not to update to 01.00.1700 (not supported yet, commit 965db8e, "
                            "24 Dec 2026); no source says Visor runs on it either."}

# Visor: "a limit of four uninstalls before further authorization from the developers is required"
# (Oscar Liang, Tinkerglass article, user reports). After that a Discord ticket is needed.
VISOR_REMOVAL_CREDITS = 4

# Goggles 3 DUML bulk interface. Source: tinkerglass docs/dev.md and host/web Connect.svelte
# ("BULK Interface (Interface 4)", USB ID 2CA3 0020 04). DJI Assistant installs libusb-win32 (libusb0) on
# interfaces 3-7; Tinkerglass needs WinUSB on interface 4. Visor works with DJI's libusb0 (Bardwell, Dec 2026).
USB_VID = 0x2CA3
USB_PID = 0x0020
USB_IFACE = 4
# wdi-simple --type: 0=WinUSB, 1=libusb-win32 (pbatard/libwdi examples/wdi-simple.c usage()).
DRIVERS = {
    "tinkerglass": {"type": 0, "name": "WinUSB"},
    "dji": {"type": 1, "name": "libusb-win32 (libusb0)"},
}

SRC_TG_README = "https://github.com/tinkerglass-org/tinkerglass/blob/965db8e/README.md"
SRC_TG_DEV = "https://github.com/tinkerglass-org/tinkerglass/blob/965db8e/docs/dev.md"
SRC_TG_SAFETY = "https://github.com/tinkerglass-org/tinkerglass/blob/965db8e/docs/safety.md"
SRC_TG_1700 = "https://github.com/tinkerglass-org/tinkerglass/commit/965db8e"
SRC_OSCAR_VISOR = "https://oscarliang.com/dji-goggles-3-visor-analog-review/"
SRC_OSCAR_TG = "https://oscarliang.com/tinkerglass-mod-dji-goggles-3/"
SRC_BARDWELL = "https://www.fpvknowitall.com/visor-vs-tinkerglass-dji-goggles-3/"
SRC_VISOR_TERMS = "https://visor.technology/terms/"


@dataclass(frozen=True)
class Step:
    id: str
    en: str
    pl: str
    source: str
    driver: str | None = None        # USB driver profile this step needs on Windows
    spends_credit: bool = False      # a Visor removal
    unverified: bool = False         # comes from reviews/users, not from a vendor or source code

    def text(self, lang: str) -> str:
        return self.pl if lang == "pl" else self.en


S = Step  # shorter tables

STEP_BACKUP = S("backup", "Copy the SD card's DVR files off the goggles; note your Visor and Tinkerglass settings.",
                "Skopiuj nagrania DVR z karty SD; zapisz ustawienia Visora i Tinkerglass.", SRC_OSCAR_VISOR)
STEP_NO_UPDATE = S("no-update", "Do not accept any firmware update in DJI Fly / DJI Assistant 2 (stay on 01.00.1600).",
                   "Nie przyjmuj aktualizacji firmware w DJI Fly / DJI Assistant 2 (zostań na 01.00.1600).", SRC_TG_1700)

# Each transition is a list of steps, run in order. Composite switches go through "stock".
TRANSITIONS: dict[tuple[str, str], list[Step]] = {
    ("visor", "stock"): [
        STEP_BACKUP,
        S("visor-remove", "Visor website > Device Management > Remove for these goggles (spends one removal credit).",
          "Strona Visora > Device Management > Remove dla tych gogli (zużywa jeden kredyt deinstalacji).",
          SRC_OSCAR_VISOR, spends_credit=True),
        S("factory-reset", "Factory reset the goggles.", "Przywróć gogle do ustawień fabrycznych.", SRC_OSCAR_VISOR),
        S("reflash-1", "DJI Assistant 2: reinstall official firmware 01.00.1600 (1st time).",
          "DJI Assistant 2: wgraj ponownie oficjalny firmware 01.00.1600 (1. raz).", SRC_OSCAR_VISOR, driver="dji"),
        S("reflash-2", "DJI Assistant 2: reinstall official firmware 01.00.1600 again (the reviewer did it twice).",
          "DJI Assistant 2: wgraj 01.00.1600 drugi raz (recenzent robił to dwukrotnie).", SRC_OSCAR_VISOR,
          driver="dji", unverified=True),
        STEP_NO_UPDATE,
    ],
    ("stock", "visor"): [
        S("driver-dji", "Windows: put interface 4 back on DJI's libusb0 driver (modeswitch.py driver dji).",
          "Windows: przywróć sterownik DJI libusb0 na interfejsie 4 (modeswitch.py driver dji).", SRC_TG_DEV,
          driver="dji"),
        S("visor-companion", "Run Visor Companion > Open website > Install Visor (needs Visor's online approval).",
          "Uruchom Visor Companion > Open website > Install Visor (wymaga zgody online Visora).", SRC_OSCAR_VISOR,
          driver="dji"),
        S("visor-analog", "Visor: Installed plugins > enable Analog, then restart the goggles.",
          "Visor: Installed plugins > włącz Analog, potem zrestartuj gogle.", SRC_OSCAR_VISOR),
        S("visor-check", "On the goggles: Status > Switch shows analog (10-20 s to switch).",
          "Na goglach: Status > Switch pokazuje analog (przełączenie 10-20 s).", SRC_OSCAR_VISOR),
        STEP_NO_UPDATE,
    ],
    ("stock", "tinkerglass"): [
        S("driver-tg", "Windows: WinUSB on BULK Interface (Interface 4), USB ID 2CA3 0020 04 "
                       "(modeswitch.py driver tinkerglass).",
          "Windows: WinUSB na BULK Interface (Interface 4), USB ID 2CA3 0020 04 (modeswitch.py driver tinkerglass).",
          SRC_TG_DEV, driver="tinkerglass"),
        S("tg-connect", "Chrome/Edge: tinkerglass.org/app > Connect; accept the risk dialog.",
          "Chrome/Edge: tinkerglass.org/app > Connect; zaakceptuj okno ryzyka.", SRC_TG_README, driver="tinkerglass"),
        S("tg-select", "Tick Analog FPV yourself: it is NOT preselected.",
          "Zaznacz Analog FPV ręcznie: NIE jest domyślnie wybrany.", SRC_TG_README, driver="tinkerglass"),
        S("tg-try", "Click Try (RAM only, gone after a restart) and fly once before a real install.",
          "Kliknij Try (tylko RAM, znika po restarcie) i polataj raz przed prawdziwą instalacją.", SRC_TG_README,
          driver="tinkerglass"),
        S("tg-install", "Install; turn on start at power-on only if you want it. Bypass at boot: tap BACK from power-on "
                        "to about 25 s.",
          "Install; start przy włączeniu tylko jeśli chcesz. Obejście przy starcie: stukaj BACK od włączenia do ok. 25 s.",
          SRC_TG_SAFETY, driver="tinkerglass"),
        STEP_NO_UPDATE,
    ],
    ("tinkerglass", "stock"): [
        STEP_BACKUP,
        S("tg-uninstall", "tinkerglass.org/app > Uninstall (puts the goggles' files back).",
          "tinkerglass.org/app > Uninstall (przywraca pliki gogli).", SRC_OSCAR_TG, driver="tinkerglass"),
        S("factory-reset", "Factory reset the goggles (Visor wants a clean state, ADB ever enabled counts).",
          "Przywróć ustawienia fabryczne (Visor wymaga czystego stanu, liczy się też wcześniej włączone ADB).",
          SRC_OSCAR_VISOR),
        S("reflash-1", "DJI Assistant 2: reinstall official firmware 01.00.1600 (1st time).",
          "DJI Assistant 2: wgraj ponownie oficjalny firmware 01.00.1600 (1. raz).", SRC_OSCAR_VISOR, driver="dji"),
        S("reflash-2", "DJI Assistant 2: reinstall official firmware 01.00.1600 again.",
          "DJI Assistant 2: wgraj 01.00.1600 drugi raz.", SRC_OSCAR_VISOR, driver="dji", unverified=True),
        STEP_NO_UPDATE,
    ],
}


def route(src: str, dst: str) -> list[tuple[str, str]]:
    """Legs of a switch. Visor <-> Tinkerglass always passes through stock."""
    if src == dst:
        return []
    if (src, dst) in TRANSITIONS:
        return [(src, dst)]
    return [(src, "stock"), ("stock", dst)]


def steps_for(src: str, dst: str) -> list[tuple[str, Step]]:
    """Flattened (leg target, step) list; a step shared by both legs (no-update) is kept once, at the end."""
    out: list[tuple[str, Step]] = []
    legs = route(src, dst)
    for i, (a, b) in enumerate(legs):
        for st in TRANSITIONS[(a, b)]:
            if st.id == "no-update" and i < len(legs) - 1:
                continue
            out.append((b, st))
    return out


class Refused(Exception):
    """A move this tool will not plan; the message says why and what to do."""


@dataclass
class Journal:
    state: str = "stock"
    fw: str = SUPPORTED_FW
    credits_used: int = 0
    discord_approved: bool = False
    target: str | None = None
    step: int = 0
    history: list[dict] = field(default_factory=list)

    @classmethod
    def load(cls, path: str) -> "Journal":
        with open(path, encoding="utf-8") as f:
            d = json.load(f)
        if d.get("version") != JOURNAL_VERSION:
            raise SystemExit(f"{path}: unknown journal version {d.get('version')!r}")
        d.pop("version")
        j = cls(**d)
        j.validate()
        return j

    def save(self, path: str) -> None:
        self.validate()
        d = {"version": JOURNAL_VERSION, **self.__dict__}
        tmp = path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(d, f, indent=2, ensure_ascii=False)
            f.write("\n")
        os.replace(tmp, path)

    def validate(self) -> None:
        if self.state not in STATES:
            raise SystemExit(f"journal: unknown state {self.state!r}")
        if self.target is not None and self.target not in STATES:
            raise SystemExit(f"journal: unknown target {self.target!r}")
        if not 0 <= self.credits_used <= 99:
            raise SystemExit("journal: credits_used out of range")

    def log(self, event: str, **kw) -> None:
        self.history.append({"at": _dt.datetime.now().isoformat(timespec="seconds"), "event": event, **kw})

    @property
    def credits_left(self) -> int:
        return max(0, VISOR_REMOVAL_CREDITS - self.credits_used)


def check_move(j: Journal, dst: str) -> list[str]:
    """Raise Refused for an unsafe switch; return warnings for a risky one."""
    warnings: list[str] = []
    if dst not in STATES:
        raise Refused(f"unknown target {dst!r}; choose one of {', '.join(STATES)}")
    if j.target is not None:
        raise Refused(f"a switch to {j.target} is in progress (step {j.step + 1}); finish it with `done` or `abort`")
    if dst == j.state:
        raise Refused(f"already in {dst}")
    if j.fw in BLOCKED_FW:
        raise Refused(f"firmware {j.fw}: {BLOCKED_FW[j.fw]}")
    if j.fw != SUPPORTED_FW:
        raise Refused(f"firmware {j.fw}: both Visor and Tinkerglass are only known to work on {SUPPORTED_FW}; "
                      f"get the goggles to {SUPPORTED_FW} with DJI Assistant 2 first, then `init --fw {SUPPORTED_FW}`")
    if any(st.spends_credit for _, st in steps_for(j.state, dst)):
        if j.credits_left == 0 and not j.discord_approved:
            raise Refused("no Visor removal credit left (4 used); open a Visor Discord ticket, then "
                          "`init ... --discord-approved` once they allow another removal")
        if j.credits_left == 1:
            warnings.append("this spends your LAST Visor removal credit; the next removal needs Visor's permission")
        warnings.append("Visor terms: removing software does not automatically release the token for another device "
                        f"({SRC_VISOR_TERMS})")
    if dst == "visor":
        warnings.append("switching back to Visor later will spend another removal credit")
    return warnings


def fmt_step(n: int, leg: str, st: Step, lang: str) -> str:
    flags = []
    if st.driver:
        flags.append(f"driver={DRIVERS[st.driver]['name']}")
    if st.spends_credit:
        flags.append("SPENDS 1 VISOR CREDIT" if lang != "pl" else "ZUŻYWA 1 KREDYT VISORA")
    if st.unverified:
        flags.append("unverified (review/users)" if lang != "pl" else "niezweryfikowane (recenzja/użytkownicy)")
    tail = f"  [{'; '.join(flags)}]" if flags else ""
    return f"{n:2d}. ({leg}) {st.text(lang)}{tail}\n      source: {st.source}"


def wdi_command(profile: str, exe: str = "wdi-simple.exe") -> list[str]:
    d = DRIVERS[profile]
    return [exe, "--vid", f"0x{USB_VID:04X}", "--pid", f"0x{USB_PID:04X}", "--iid", str(USB_IFACE),
            "--type", str(d["type"]), "--name", "DJI Goggles 3 BULK Interface (Interface 4)"]


def zadig_steps(profile: str) -> str:
    return (f"Zadig (https://zadig.akeo.ie): Options > List All Devices > 'BULK Interface (Interface 4)' "
            f"(USB ID 2CA3 0020 04; all five DJI bulk interfaces share the name, only the number differs) > "
            f"{DRIVERS[profile]['name']} > Replace Driver > replug. Undo: Device Manager > that interface > Driver > "
            f"Roll Back. Source: {SRC_TG_DEV}")


# ----------------------------------------------------------------------------------------------- CLI

def _load_or_die(path: str) -> Journal:
    if not os.path.exists(path):
        raise SystemExit(f"no journal at {path}; start with `init --state <stock|visor|tinkerglass> --fw 01.00.1600`")
    return Journal.load(path)


def cmd_init(a) -> int:
    if os.path.exists(a.journal) and not a.force:
        print(f"{a.journal} exists; add --force to overwrite it", file=sys.stderr)
        return 2
    j = Journal(state=a.state, fw=a.fw, credits_used=a.credits_used, discord_approved=a.discord_approved)
    j.log("init", state=a.state, fw=a.fw, credits_used=a.credits_used)
    j.save(a.journal)
    print(f"journal written: {a.journal}")
    return cmd_status(a)


def cmd_status(a) -> int:
    j = _load_or_die(a.journal)
    print(f"state: {j.state}   firmware: {j.fw}   Visor removal credits left: {j.credits_left}/{VISOR_REMOVAL_CREDITS}"
          + ("   (Discord approval recorded)" if j.discord_approved else ""))
    if j.fw in BLOCKED_FW:
        print(f"WARNING: {BLOCKED_FW[j.fw]}")
    if j.target:
        steps = steps_for(j.state, j.target)
        leg, st = steps[j.step]
        print(f"switching to {j.target}: step {j.step + 1}/{len(steps)}")
        print(fmt_step(j.step + 1, leg, st, a.lang))
    return 0


def cmd_plan(a) -> int:
    j = _load_or_die(a.journal)
    try:
        warnings = check_move(j, a.target)
    except Refused as e:
        print(f"REFUSED: {e}", file=sys.stderr)
        return 3
    print(f"{j.state} -> {a.target} via {' -> '.join([j.state] + [b for _, b in route(j.state, a.target)])}")
    for w in warnings:
        print(f"WARNING: {w}")
    for n, (leg, st) in enumerate(steps_for(j.state, a.target), 1):
        print(fmt_step(n, leg, st, a.lang))
    return 0


def cmd_begin(a) -> int:
    j = _load_or_die(a.journal)
    try:
        warnings = check_move(j, a.target)
    except Refused as e:
        print(f"REFUSED: {e}", file=sys.stderr)
        return 3
    for w in warnings:
        print(f"WARNING: {w}")
    j.target, j.step = a.target, 0
    j.log("begin", target=a.target)
    j.save(a.journal)
    return cmd_status(a)


def cmd_done(a) -> int:
    j = _load_or_die(a.journal)
    if not j.target:
        print("no switch in progress; start one with `begin <target>`", file=sys.stderr)
        return 2
    steps = steps_for(j.state, j.target)
    leg, st = steps[j.step]
    j.log("done", step=st.id, leg=leg)
    if st.spends_credit:
        j.credits_used += 1
        if j.credits_used > VISOR_REMOVAL_CREDITS:
            j.discord_approved = False  # one approval covers one extra removal
    j.step += 1
    # a finished leg moves the state, so an abort later starts from where the goggles really are
    if j.step == len(steps) or steps[j.step][0] != leg:
        prev, j.state = j.state, leg
        consumed = sum(1 for lg, _ in steps if lg == leg)
        j.step -= consumed
        j.log("state", state=leg, previous=prev)
        print(f"leg finished: goggles are now {leg}")
        if j.state == j.target:
            j.target, j.step = None, 0
            j.log("finished", state=leg)
            print(f"switch finished: {leg}")
    j.save(a.journal)
    return cmd_status(a)


def cmd_abort(a) -> int:
    j = _load_or_die(a.journal)
    if not j.target:
        print("no switch in progress")
        return 0
    steps = steps_for(j.state, j.target)
    leg, st = steps[j.step]
    j.log("abort", target=j.target, at_step=st.id)
    print(f"aborted before '{st.id}'. Recorded state stays {j.state}. If you already did part of the "
          f"{j.state} -> {leg} leg, the goggles may be in between: finish that leg or return them to stock.")
    j.target, j.step = None, 0
    j.save(a.journal)
    return 0


def cmd_driver(a) -> int:
    cmd = wdi_command(a.profile, a.wdi)
    print(f"interface {USB_IFACE} of USB {USB_VID:04X}:{USB_PID:04X} -> {DRIVERS[a.profile]['name']}")
    print("command: " + " ".join(f'"{c}"' if " " in c else c for c in cmd))
    print("manual: " + zadig_steps(a.profile))
    if not a.run:
        print("(printed only; add --run on Windows to execute it)")
        return 0
    if platform.system() != "Windows":
        print("REFUSED: --run works on Windows only (Linux needs a udev rule, not a driver; see tinkerglass docs/dev.md)",
              file=sys.stderr)
        return 3
    exe = shutil.which(a.wdi) or (a.wdi if os.path.isfile(a.wdi) else None)
    if not exe:
        print(f"REFUSED: {a.wdi} not found; build it from https://github.com/pbatard/libwdi (examples/wdi-simple) or "
              "use the Zadig steps above", file=sys.stderr)
        return 3
    cmd[0] = exe
    return subprocess.call(cmd)


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Switch one DJI Goggles 3 between Visor, Tinkerglass and stock, safely.")
    p.add_argument("--journal", default=DEFAULT_JOURNAL, help=f"state file (default {DEFAULT_JOURNAL})")
    p.add_argument("--lang", choices=("en", "pl"), default="en")
    sub = p.add_subparsers(dest="cmd", required=True)

    i = sub.add_parser("init", help="record the goggles' current state")
    i.add_argument("--state", choices=STATES, required=True)
    i.add_argument("--fw", required=True, help="firmware shown in DJI Fly / Assistant, e.g. 01.00.1600")
    i.add_argument("--credits-used", type=int, default=0, help="Visor removals already spent (0-4)")
    i.add_argument("--discord-approved", action="store_true", help="Visor allowed one more removal past the 4")
    i.add_argument("--force", action="store_true", help="overwrite an existing journal")
    i.set_defaults(func=cmd_init)

    sub.add_parser("status", help="where the goggles are").set_defaults(func=cmd_status)
    for name, fn, h in (("plan", cmd_plan, "show the steps of a switch, change nothing"),
                        ("begin", cmd_begin, "start a switch")):
        s = sub.add_parser(name, help=h)
        s.add_argument("target", choices=STATES)
        s.set_defaults(func=fn)
    sub.add_parser("done", help="mark the current step done").set_defaults(func=cmd_done)
    sub.add_parser("abort", help="stop a switch").set_defaults(func=cmd_abort)

    d = sub.add_parser("driver", help="Windows USB driver for interface 4")
    d.add_argument("profile", choices=tuple(DRIVERS))
    d.add_argument("--run", action="store_true", help="execute wdi-simple (Windows only)")
    d.add_argument("--wdi", default="wdi-simple.exe", help="path to libwdi's wdi-simple")
    d.set_defaults(func=cmd_driver)
    return p


def main(argv: list[str] | None = None) -> int:
    a = build_parser().parse_args(argv)
    return a.func(a)


if __name__ == "__main__":
    sys.exit(main())
