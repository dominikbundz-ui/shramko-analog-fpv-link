# 20 — tinkerglass-mod-analog (analog, the released own-radio mod)

Repo: `tinkerglass-org/tinkerglass-mod-analog` — *"Analog 5.8 GHz video, received by the goggles' own radio."*
AGPL-3.0-or-later. `mod.json` version **0.8.1**, maturity **stable**. Platforms: `zv902` (G3) fw 01.00.1600,
`zv300` (N3) fw 01.00.0900. Built on **OpenDJI (LAP87, MIT)** receive hook/loader/decoder; HUD from **AnalG3N**.
This is the same family as our own OpenDJI-based work.

## What it does (declared capabilities)

Receives analog FM 5.8 GHz on the O4 radio; adds an **ANALOG** row to the stock *Select Aircraft* menu; streams
samples over USB into an `analog_view` process that FM-demodulates NTSC/PAL and renders on VIDEO0 below the stock
UI; combines all four antennas on the CP core; sets panel timing to the field rate (NTSC 59.94, PAL 50);
records via the goggles' own recorder. Usable channels 5470–5969 MHz, 10/20 MHz bandwidth. Tested on NTSC on
bench and in flight; PAL confirmed only by pilot reports **[unverified]**. Latency ~27 ms camera-to-eye
(~6 ms worse than a SkyZone 04X Pro) **[unverified]**.

## Our source-read verdict (files: mod.json, contract.json, entry.c, capture.c, see_through.c, record.c, movtime.c, playback.c, hook/hook.c, hook/cp_hook.c, view/load.c)

### Receive-only — supported in code, but not a hard guarantee
- `hook.c` / `cp_hook.c` have **no transmit path** and no PA/TX-enable writes. Header asserts: *"It only receives:
  writes to the transmitter and to the cores' release registers are refused."*
- Enforcement is `is_write_forbidden()`, a **two-range denylist** (TXDFE `0x52080000–0x520a0000`; CP/TX core
  release `0x50013150–0x50013160`) applied to **one** generic host command (`CMD_W32_BATCH`) that otherwise
  writes any host-supplied address. So it's a **denylist, not an allowlist** — a compromised/hostile host could
  poke other registers. And `load.c` widens the band table to 5470–5970 MHz without stating whether that table
  governs TX power. **Verdict:** strong evidence of RX-only intent, no TX path in the decode cores, but not a
  cryptographic guarantee. For an RF-compliance claim this matters.

### Write surface (what actually gets modified) — on Goggles 3 (our device)
| Target | What | Reversible? |
|---|---|---|
| **Radio RAM** | hook, SPI gain, calibration path words (`pk_cal_align`, G3 path mode 3→2), MPU regions | ✅ volatile; reload stock on exit / power-cycle |
| **`/dev/mem`** | panel PLL shifted ≤**250 ppm** | ✅ restored after |
| **`/proc/<pid>/mem`** of `dji_media_server` | one instruction → NOP (capture every field) | ⚠ restored on request/process restart, **but the partial-write error path does not roll back** |
| **SD card recordings** | `movtime.c` rewrites `stts` deltas + duration fields **in place** in the MOV files | ❌ **no backup, not reversible by the code** |
| **Camera "see-through" view** | turned off before analog starts (`see_through.c`) | ⚠ not turned back on in that file |

**No writes to `/system` or `/vendor` on G3** in the files read. `view/load.c` does run `fastboot flash:` on the
**stock** stage images during radio bringup (hook itself via `mw` to RAM) — see
[`00-hardware-sparrow2.md`](00-hardware-sparrow2.md).

### On Goggles N3 the "no /vendor" claim breaks
`contract.json` sets the N3 view binary path to **`/vendor/tg_analog_analog_view`** — so on N3 the installer
places a file under `/vendor`. (Low risk on a userdebug/no-dm-verity build, which our `AGENTS.md` notes `zv902`
is, but the blanket "no partition writes" wording is **inaccurate for N3**.)

### Version gating — conservative and safe
`load.c` compares actual stock words at known addresses and, on mismatch, reports *"unknown firmware … leaving it
alone"* and writes nothing. UI build checked via `libew_gls.so` (G3 **38460** / N3 **29024**). Addresses are
hard-coded **per firmware** in `contract.json` → **offsets are not portable**; reproducing on a different build
needs re-RE. The failure mode is safe-refuse, not brick.

## Takeaways for our project
1. The architecture (demod on A55 host + RX hook on Sparrow2 + overlay) is the **same family as our OpenDJI
   line** — this is convergent prior art, worth diffing against our `demod/` and `tools/` work.
2. The RX-only denylist and the non-reversible SD rewrite are **things to do better** in our own build (prefer an
   allowlist; always back up before touching user recordings).
3. The build-number gate (38460) vs our goggles (build 32055) must be reconciled before any offset reuse — see
   [`README.md`](README.md).

Sources: our source-read reports (session 2026-12-21) + [`90-sources.md`](90-sources.md).
