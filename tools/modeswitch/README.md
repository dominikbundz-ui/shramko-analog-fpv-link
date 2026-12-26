# modeswitch: Visor and Tinkerglass as two modes of one pair of DJI Goggles 3

Visor and Tinkerglass cannot be installed at the same time (why: [VISOR-AS-TINKERGLASS-MOD.md](../../docs/port/VISOR-AS-TINKERGLASS-MOD.md)).
The only way to have both on one unit is to switch between them, and that is where units get stuck: a Visor
removal credit spent by accident, a firmware update to 01.00.1700, the wrong Windows USB driver, Analog not ticked
in Tinkerglass. This tool turns each switch into a checked, recorded sequence.

**It never talks to the goggles.** No ADB, USB or DUML. You tell it the firmware and the state; it plans, guards and
keeps a journal. The only command it can execute is the Windows USB driver change, with `--run`, on Windows.

## What it does

| Feature | Detail |
|---|---|
| Plans every switch | stock / Visor / Tinkerglass in any direction; Visor ↔ Tinkerglass always via stock (factory reset + official 01.00.1600, twice) |
| Counts Visor credits | 4 removals; warns on the last one, refuses with none left until you record Visor's Discord approval |
| Firmware lock | refuses anything but 01.00.1600; names 01.00.1700 explicitly (Tinkerglass warning, 24 Dec 2026) |
| USB driver per mode | interface 4 of `2CA3:0020`: WinUSB for Tinkerglass, DJI's libusb0 for DJI Assistant 2 and Visor; prints the libwdi `wdi-simple` command and the Zadig steps |
| Resumable | `done` after each step; the state moves after each finished leg, so `abort` leaves an honest record |
| Sources | every step prints the page it comes from; steps known only from reviews are marked unverified |
| Polish | `--lang pl` |

## Quick start

```bash
M="python -X utf8 -I tools/modeswitch/modeswitch.py"
$M init --state visor --fw 01.00.1600 --credits-used 0   # how your goggles are today
$M --lang pl plan tinkerglass                            # see the 11 steps, nothing changes
$M begin tinkerglass                                     # start
$M done                                                  # after each step you did
$M status
$M driver tinkerglass                                    # driver command + Zadig steps (add --run on Windows)
```

`--journal <file>` keeps the state somewhere else (default `~/.shramko-modeswitch.json`).

## Driver switching on Windows

Tinkerglass needs **WinUSB** on *BULK Interface (Interface 4)*, USB ID `2CA3 0020 04`; DJI Assistant 2 installs
**libusb-win32 (libusb0)** on interfaces 3–7 and Visor works with that ([tinkerglass docs/dev.md](https://github.com/tinkerglass-org/tinkerglass/blob/965db8e/docs/dev.md);
[Bardwell](https://www.fpvknowitall.com/visor-vs-tinkerglass-dji-goggles-3/)). `driver <tinkerglass|dji> --run` calls
`wdi-simple --vid 0x2CA3 --pid 0x0020 --iid 4 --type 0|1` from [libwdi](https://github.com/pbatard/libwdi) (the library
inside Zadig). It is not bundled: build it from source or use the printed Zadig steps.

## Tested

- `tests/test_modeswitch.py`: 14 tests, offline (routes, credits, Discord override, firmware refusal, resumable
  legs, abort, driver command, no device code).
- **Not tested on goggles or on Windows.** The step order comes from the cited reviews and Tinkerglass docs; the
  driver command is built from libwdi's documented options but has not been run.
