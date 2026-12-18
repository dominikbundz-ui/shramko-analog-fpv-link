# Tinkerglass analog mod v0.6.0 against our v0.3.1-alpha: what we can port

Status: survey, 2026-12-18. Nothing is ported by this document; no Tinkerglass file is copied into this repo yet.

**Reference, read-only:** [tinkerglass-org/tinkerglass-mod-analog](https://github.com/tinkerglass-org/tinkerglass-mod-analog)
at commit [`8f1d34b22454f5da540c87a46fb7d7d121500d7b`](https://github.com/tinkerglass-org/tinkerglass-mod-analog/tree/8f1d34b22454f5da540c87a46fb7d7d121500d7b)
(2026-12-18, "Merge pull request #26"), `mod.json` version `0.6.0`, maturity `stable`, platform `zv902` `1.0.1600`.
Every `file:line` below refers to that commit. The licence and attribution terms are in
[THIRD_PARTY.md](../../THIRD_PARTY.md#tinkerglass-analog-mod-pinned-for-porting).

**Ours:** v0.3.1-alpha ([STATUS.md](../STATUS.md)): luma only, two receive lanes (antenna A / B, one per 1 ms chunk,
[`stream_ph.h`](../../demod/stream/stream_ph.h)), fixed receiver gain index 0, whole-field writer. Hook verified on
firmware **01.00.1400** only ([ECOSYSTEM-VERDICT.md](../latency/ECOSYSTEM-VERDICT.md), row "Firmware 01.00.1600";
[KNOWLEDGE.md](../KNOWLEDGE.md)). Tinkerglass refuses to run on anything but **01.00.1600 (UI build 38460)**
(`README.md` "Status"; `mod.json` `platforms`).

## Ratings

- **PORT**: pure algorithm on the goggles' A55 (or a PC), fed by data we already have. Can be taken now, behind a flag,
  judged first on our recorded captures (`demod/data/`), as [KNOWLEDGE.md](../KNOWLEDGE.md) requires.
- **ADAPT**: the idea is portable, but its input or its actuator differs from ours (our stream carries int8 phase
  increments, not I/Q; our gain path is `rx_gain.py`; our writer is different). Needs our own glue and a re-measure.
- **1600-ONLY**: depends on addresses, code words or library layouts that Tinkerglass verified on 01.00.1600 only.
  Usable as-is on a 01.00.1600 unit (re-checked at run time by their own word checks); blocked on 01.00.1400 until the
  same words are found and checked there.

## Which firmware the port targets

The owner's test unit runs **01.00.1600** (Dominik, 2026-12-18; UI build number not yet read). That is Tinkerglass's
firmware, not ours: on that unit the 1600-ONLY items are the *verified* path, and our own v0.3.1 hook, daemon and
`rx_gain.py` tables (verified on 01.00.1400 only) become the unverified ones. So, for that unit:

- 1600-ONLY items can be ported with their constants, keeping Tinkerglass's run-time word checks (they refuse to write
  on any mismatch). Our device-safety rules still apply: read and hash every word before a write, with a restore path.
- Before running any of *our* release on it, check that our hook gate (`0x0000a625 @ 0x898`) and every word our
  daemon and `rx_gain.py` touch read the same on that unit. Until then our v0.3.1 is untested on 01.00.1600.
- The UI build number of the unit must be read and compared with 38460 before the Android-side items (UI row, GFSK
  sleep, recorder) are tried.
- Goggles N3 are out of scope here: Tinkerglass and this project are Goggles 3 only.

## The six main features

| # | Tinkerglass feature (where) | What we have | Rating | Why, and the first step |
|---|---|---|---|---|
| 1 | **Colour**, NTSC and PAL: chroma band-pass decimated by 4, burst-phase rotation, colour killer (burst floor 0.2 of nominal, 0.8 line-to-line coherence, 3 votes), PAL V-switch and delay-line averaging, auto colour control (`view/fm_cvbs_demod.c:22-31,70-75,498-600`, SPDX **MIT**, from OpenDJI) | B&W ([#20](https://github.com/AndriiShramko/shramko-analog-fpv-link/issues/20)); offline feasibility [`chroma.py`](../../demod/dsp/chroma/chroma.py); live decoder candidate c1 in our open draft PR #2 (`claude/live-sync-92`) | **ADAPT** | Their decoder runs on demodulated luma at 15.36 MS/s, which we also have; but our phase stream is int8 at 127 codes = π and may be 2:1 averaged (`fmk_decim2`), and `chroma.py` measures what that costs the burst. Take the killer and the PAL delay line into PR #2's decoder; keep the LAP87 MIT notice. Our real PAL camera makes us the first to test PAL colour on air (see claim 4). |
| 2 | **4-antenna MRC**: radio's dump engine writes 8-bit I/Q of 4 receivers (`IQ8X4`); combined on Linux NEON (`view/mrc4.c`) or on the radio's idle CP core (`hook/cp_hook.c`, `hook/cp_mrc4.h`, `cp_offload`); plus headband-antenna switching (`view/headband.h`, pins `0x5200c818`, `hook/hook.c:616`) | 2 lanes, selection by default, MRC flag experimental and off ([THIRD_PARTY.md](../../THIRD_PARTY.md) patent note); [`antsel`](../../demod/dsp/antsel/README.md) | **1600-ONLY** (radio side) + **legal check** | The 4-receiver dump mask, the CP ITCM load (after checking the stock FreeRTOS Idle word) and the headband pins all live in the radio hook. The NEON combiner in `mrc4.c` is portable math, but we have no 4-antenna I/Q stream to feed it. Power-weighted combining is what US9813659B1 claims: a legal check is needed before we ship it, as our own note already says. Not legal advice. |
| 3 | **Sync flywheel**: line sync only within 1 us of prediction, 15 % correction, 6 agreeing pulses to re-phase; field lock after 2 equal lengths, ±1.5 lines window; period clamped to 250 ppm of the standard; lock dropped after 2000 lines (0.13 s) without syncs (`SYNC.md`; code in `view/fm_cvbs_demod.c`, toggled via `settings_apply`, `view/view.c:932`) | Free-running line counter + H flywheel in [`cvbs_stream.h`](../../demod/stream/cvbs_stream.h) (`CVBS_LF_FLYWHEEL`); "coast at most 2 strips" idea not benched ([KNOWLEDGE.md](../KNOWLEDGE.md)) | **PORT** | Pure decoder logic on luma. Their offline result: weak clips 23 → 0 and 12 → 0 bad fields of 33/34 (`SYNC.md` table); on goggles one bench session at about -86 dB. Their own first flywheel sheared in noise (`SYNC.md:65-69`): port the 250 ppm clamp and the 0.13 s give-up together with the window, never the window alone. First step: replay on `demod/data/raw-2026-12-11/*.iq`. |
| 4 | **Click filters** (`FM-CLICKS.md`): `click_filter=Phase impulses` (a phase thrown off and back goes midway, +2.2…2.5 dB vs single-sample), `channel_filter` (6 MHz low-pass on combined I/Q **before** the phase), `steady_black` (smoothed black level instead of each back porch) | Hold-last-good clamp at \|d\| > 2.6 (`fm_ntsc.py`, `cvbs_snap.c`); 3-tap median trial [`despiker_trial.py`](../../demod/cvbs_snap/tools/despiker_trial.py) | Phase impulses, steady black: **PORT**. Channel filter: **ADAPT** | The first two work on the discriminator output we already have. Note their finding that a single-sample replacement is *worse than off* on a weak link (6 % of samples hit) — our despiker trial should add their pair-impulse case. `channel_filter` needs complex I/Q; our goggles side only sees phase, so it would have to run on the radio's M7 in our own 1400 hook, inside a budget that is already about 77 % used ([ECOSYSTEM-VERDICT.md](../latency/ECOSYSTEM-VERDICT.md)). All of `FM-CLICKS.md` is offline only by their own statement. |
| 5 | **Fast gain**: inside the hook, per frame (0.26 ms with 4 antennas): 6 or 12 dB down when samples come within 2.5 dB of full scale, 2-4 dB up every 2 ms after 16 ms low; 44 steps of 2 dB; fallback to the goggles' slow gain (`view/fastgain.h`, `view/gain.h`, `hook/hook.c:1160-1270`, register bus `0x52008800`) | Fixed index 0 of a 14-entry R25 table via `rx_gain.py` (about 210-225 writes); step-down-only controller, not wired ([`agc`](../../demod/dsp/agc/README.md), [#33](https://github.com/AndriiShramko/shramko-analog-fpv-link/issues/33)) | Controller: **ADAPT**. In-hook actuator: **1600-ONLY** | `fastgain.h` is pure and host-tested (`test/fastgain_test.c`): its thresholds can replace our "raise compiled out" rule. The fast actuator writes the radio chips from the hook; our gain table (14 indices) and theirs (44 steps) do not match, so on 1400 the register map must be re-derived before any write; on a 1600 unit their map applies, after its words read back as expected. Their flight log: about 5800 changes in 9 min, at most 0.04 % samples lost (`README.md` "Gain"). |
| 6 | **Hook and loader**: `hook/hook.c` (SPDX **MIT**, OpenDJI `s2_ap_hook.c`), `view/load.c` (AGPL): hook at AP ITCM `0x51000`, start slot `0x898` must hold `0x0000a625`, LK jump table `0x6110bcc9…`, band table words at `0x71047078…0x7104940c` (`view/load.c:48-66`) | OpenDJI-based hook + patched daemon, release v0.3.1, verified on 01.00.1400 | **1600-ONLY**, with one open lead | `load.c:48` says "Goggles 3, fw 01.00.1600". **Lead:** our own notes give the same start slot and word for 01.00.1400 (`0000a625 @ 0x898`, [FEASIBILITY.md](../FEASIBILITY.md) §"OpenDJI (2026-12-08)", step 3) and the same 5470.5-5969.5 MHz band extension. If the Sparrow2 images are byte-identical on 1400 and 1600, the radio-side features (#2, #5) do not depend on the radio firmware version at all, only the Android side does; and our own v0.3.1 radio path would carry over to 1600 as well. Deciding test: SHA-256 of `/vendor/modem_firmware/sparrow2/*` on a 1400 unit vs a 1600 unit (read-only, [`tools/fetch_sparrow2`](../../tools/fetch_sparrow2/README.md)). |

## Other Tinkerglass features

| Feature (where) | What we have | Rating | Note |
|---|---|---|---|
| Beam chasing: panel set to the camera's field rate (59.94 / 50 Hz) within 20 ppm, lines written 1 ms before scan-out, PLL fraction trimmed by ≤ 100 ppm (`view/pace.h`, `view/trim.c`; `README.md` "The panel") | Whole-field writer, +5 ms by model ([#44](https://github.com/AndriiShramko/shramko-analog-fpv-link/issues/44)); [DISPLAY-ROUTE.md](../latency/DISPLAY-ROUTE.md) | **ADAPT** | The largest latency lever in their design. It writes a PLL register the kernel never changes after boot, shared with the DSI reference and the front camera clock (`README.md` "Safety"). Needs our own backup/restore record per [AGENTS.md](../../AGENTS.md) before any write. The DT/PLL identity check is kernel-specific, not radio-firmware-specific: verify on 1400. |
| Lost-line hold, torn-line replacement from the previous field, at most 2 fields (`hold_lost_lines`, `test/torn_test.c`) | Flywheel keeps row numbers; no hold | **PORT** | Pure decoder; pairs with #3. |
| Temporal filter (still areas mixed with the previous frame) | none | **PORT** (optional) | Costs ghosting on motion; measure before enabling. |
| 10 / 20 MHz bandwidth switch, `Native 2x` / 16:9 scaler (`view/picture.c`, Catmull-Rom NEON) | 15.36 MS/s fixed | **ADAPT** | Bandwidth is a radio-side setting (hook). The scaler is portable. |
| 2.4 GHz GFSK link put to sleep while analog is on (`view/gfsk.c`) | none | **1600-ONLY** | Stops a DJI service and talks to the module: Android-side, verified on 1600 only. |
| ANALOG row in Select Aircraft (vtable slots 11/12 of `DuStatusMenuUavSwitchItemMenuDataSource`, GOT entry in `libew_gls.so`), quick bar, HUD, DJI recorder, clip-poll cache | CLI start (`analog_start.sh`) | **1600-ONLY** | UI library layout of build 38460 (`RE-aircraft-switch.md`). The HUD renderer is AnalG3N's, relicensed to them by permission: we would need our own permission. |
| Band search and live spectrum (`view/scan.c`, `channels.c`) | Manual tune | **ADAPT** | Needs the hook's scan command on 1400. |

## Hardware claims to verify (none of these is verified by us)

| # | Claim (Tinkerglass, `8f1d34b`) | Primary source checked | Status |
|---|---|---|---|
| 1 | "From the camera to the eye it takes about **27 ms**, about 6 ms more than a Skyzone 04X Pro with the same camera (NTSC; filmed at 240 fps)" (`README.md` "Limits") | No raw clips, sample count or spread are published in the repo. A 240 fps film quantises to 4.17 ms per frame. For scale, a reviewer reports "around 16 ms" for the SKY04X Pro without a method ([Oscar Liang, comments](https://oscarliang.com/skyzone-sky04x-pro)), which does not agree with 27 − 6 = 21 ms. | **UNVERIFIED**, one setup, NTSC only. We have no measured glass-to-glass either ([#37](https://github.com/AndriiShramko/shramko-analog-fpv-link/issues/37)); the Visor figure (about 20 ms) is also third-party ([FEASIBILITY.md](../FEASIBILITY.md)). |
| 2 | The radio is "a chip of its own (**Sparrow2**) with several cores"; CP is an idle "624 MHz Cortex-M7" (`README.md` "How it works") | "Sparrow2" is the name of DJI's firmware folder `/vendor/modem_firmware/sparrow2/` and of its images (`modem-sparrow-cp`, `modem-sparrow-ap` in `view/load.c:45`), read on our goggles ([recon/sparrow2-strings-scan.md](../recon/sparrow2-strings-scan.md)). No public datasheet exists. The 624 MHz clock has no source in the repo. | Chip name: **DJI internal codename, from firmware paths only**. Core type and clock: **UNVERIFIED**. |
| 3 | The radio takes **5470 to 5969 MHz** (`README.md` "Quick bar"; `bands.h:10-11`) | DJI's official Goggles 3 spec lists 2.4000-2.4835, 5.150-5.250 and **5.725-5.850 GHz** ([dji.com/goggles-3/specs](https://www.dji.com/goggles-3/specs?set_region=US)). Tinkerglass reaches 5470-5969 by rewriting "the calibrated 5725-5875 MHz entry" of the radio's band table (`view/load.c:59-66`). | **Not a hardware spec**: a software widening of one calibrated entry. Receiver sensitivity and image rejection below 5725 and above 5875 MHz are unmeasured by anyone we know of. Our own tune at R1 5658 MHz already lies outside the calibrated entry. |
| 4 | "PAL is tested with synthetic signals only" (`README.md` "Limits") | Their statement. We ran a real PAL camera live, luma only ([ECOSYSTEM-VERDICT.md](../latency/ECOSYSTEM-VERDICT.md) "Where we are better"). | Their PAL path, including PAL colour: **UNVERIFIED on air**. PAL colour is untested anywhere. |
| 5 | Antenna mask bits R0 R1 A2 A3 map to the crossed pair / left / right fold-outs; headband switch at pins `0x5200c818` bits 0-1, about 1 us (`README.md` "Reception HUD", "The headband's antennas") | "covered by hand, 2026-12-13": one test, no data in the repo. | **UNVERIFIED** by us. |

Also open on our side: [FEASIBILITY.md](../FEASIBILITY.md) records early recon on "fw 01.00.1600, build 32055",
but build 32055 is 01.00.1400 (draft PR #4); Tinkerglass accepts only UI build 38460 (01.00.1600).
Which firmware a given test unit runs must be read from the unit before any port is tried on it.

## Suggested order

1. Offline, no goggles: sync flywheel (#3) with lost-line hold, phase-impulse click filter and steady black (#4), on our
   recordings, against today's decoder. These are the PORT items.
2. Colour (#1) inside PR #2's decoder, with their colour killer.
3. On the owner's 01.00.1600 unit, read-only: the UI build number and the SHA-256 of `/vendor/modem_firmware/sparrow2/*`, compared with the hashes recorded in [recon/sparrow2-strings-scan.md](../recon/sparrow2-strings-scan.md). [FEASIBILITY.md](../FEASIBILITY.md) labels that pull (tests GGL-P2/P3) "fw 01.00.1600, build 32055", but build 32055 is 01.00.1400 and 38460 is 01.00.1600 (the companion survey `docs/port/FW-1400-1600-HOOKS.md`, draft PR #4), so those are most likely 1400 hashes. Note that Tinkerglass always stages the `za530_pro` image set, whose hook addresses equal our 1400 hook's (same survey): the image set, not the goggles build, is what the radio-side constants are keyed to. The answer decides whether #2, #5 and #6 are tied to 1600 and whether our v0.3.1 runs there unchanged.
4. Fast-gain controller (#5) on the host harness, replacing the step-down-only rule.
5. Beam chasing, only with a written backup and restore of the PLL register.
