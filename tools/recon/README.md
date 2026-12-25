# tools/recon — read-only Goggles 3 diagnostic (Phase 1)

`goggles_recon.py` answers the make-or-break question for a software-only analog path: does Goggles 3 expose an
authorized way to get the radio's raw I/Q samples to the CPU? (See [../../docs/ROADMAP.md](../../docs/ROADMAP.md).)

**It is read-only.** It runs only a fixed list of read commands (`getprop`, `cat /proc/...`, `dmesg`, `ls`,
`sha256sum` of modem-firmware files for cataloguing). It never writes to the device — no partition writes, no
remount, no firmware change, no `/system`, no bootloader, no modem write — and there is no code path that could.
It does not modify or disassemble firmware, and it does not bypass anything.

## Prerequisites

1. A DJI Goggles 3 connected over USB with temporary root enabled by
   [Shramko Goggles Link](https://github.com/AndriiShramko/shramko-goggles-link) (one in-memory DUML frame; no
   flash write). That root goes away on power-off.
2. `adb` available (e.g. `platform-tools`).

## Run

```bash
# see exactly what it would do, run nothing:
python -X utf8 -I tools/recon/goggles_recon.py --dry-run

# real read-only run (writes results to a folder OUTSIDE git):
python -X utf8 -I tools/recon/goggles_recon.py --serial <ADB_SERIAL> --out /u/DJI-analog/recon-out
```

It refuses to run unless the device reports model `e3t_zv902` (Goggles 3), so you cannot point it at the wrong
device by accident (`--force-model` overrides, for your own other unit).

## `lk_fastboot_recon.py` — read-only LK-fastboot observation (Phase O1)

Answers the first, read-only half of the research question that gates unlocking *other* HD systems on Goggles 3:
does the Sparrow2 Little Kernel (LK) fastboot enforce an image signature, or accept arbitrary images? (See
[../../docs/open-ofdm/60-unlock-hd-research-plan.md](../../docs/open-ofdm/60-unlock-hd-research-plan.md).)

**It is read-only.** It runs only `fastboot getvar ...` / `fastboot devices`; a hard guard refuses every write or
reboot verb (`flash`, `erase`, `boot`, `oem`, `reboot`, …), and there is no code path that writes to the radio.
It does **not** bring the radio into LK (that is the external, RAM-only OpenDJI bring-up) and it does **not**
perform the accept/reject signature probe — that is a device WRITE and belongs in a separate, backup-gated tool.

```bash
python -X utf8 -I tools/recon/lk_fastboot_recon.py --dry-run
python -X utf8 -I tools/recon/lk_fastboot_recon.py --serial <FASTBOOT_SERIAL> --expect-product <substr> --out /u/DJI/lk-out
```

A real run requires `--serial` (from `fastboot devices`) — it will not pick a device (two DJI units can share a
VID:PID; the serial is matched exactly, not as a substring). It then reads `getvar product` and **refuses unless
the product contains `--expect-product`** (verified model identity, per `AGENTS.md`); `--force-model` skips that
gate for your own unit. Output goes to `--out` (gitignored `lk-out/` by default); **strip serials before sharing.**
The guard and these checks are covered by `tests/test_lk_fastboot_guard.py`. Status: **scaffold, not yet run on
hardware.**

## What to send

A test report is one of the most useful contributions. Run `--dry-run` to see the commands, run the real scan on
your goggles, **review the output and remove any serial numbers**, and attach `recon-report.json` plus the
relevant `*.txt` to an issue with the `test-on-your-goggles` label. That builds the evidence base across firmware
versions without anyone writing to a device.
