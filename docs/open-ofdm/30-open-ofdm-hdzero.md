# 30 — Open OFDM / HDZero (the digital branch)

This is the **digital-HD** cousin of the analog mod: instead of FM, it receives **5.8 GHz OFDM** (HDZero-class)
video on the same O4 radio. It is the most important precedent for the goal "unlock other HD systems", because it
is the first public project to run a **clean-room digital receiver** on Sparrow2.

## Repos (read 2026-12-21)

| Repo | Role | Status |
|---|---|---|
| `fpvdangy/dji-goggles-3-dangy-ofdm` | Main user-facing fork (host display, DVR, UX). Receive-only, HDZero-compatible OFDM, G3 fw 01.00.1600. | Experimental; releases `v0.2.1`, `v0.2.0-experimental`. Top dirs: `hook/ dsp/ ant4/ ant4u/ docs/ view/ tools/`. |
| `earlynerd/tinkerglass-mod-open-ofdm` | Upstream OpenOFDM mod (the DSP engine + original mod). | Dev/Alpha. **Live OpenOFDM VTX reception not validated on physical hardware.** |
| `4O6FPV/tinkerglass-mod-open-ofdm` | Mirror/twin of earlynerd. | Same alpha caveat. |
| `0x796935/tinkerglass-mod-hdzero` | HDZero-specific demodulator variant (E3T demod). | Dev/Alpha, same caveat. |
| `denis-sher/dji-g3-hdzero` | Another HDZero-on-G3 effort. | — |

## Mechanism (from README / docs/TECHNICAL.md / PLAN.md source reads)

- **Install:** tinkerglass platform; `./tg dev push open_ofdm --experimental` → *"RAM-install … (reboot undoes
  it; alpha mods require --experimental)."* Firmware must be exactly **01.00.1600**.
- **Replace, don't read.** The mod *"replaces stock ap.img, cp.img, and dsp.img in volatile RAM"*, loading its
  own **clean-room** `ap_ofdm.bin`, `cp_ofdm.bin`, `dsp_boot.bin`, `dsp_rpc.bin`. With the opt-in `--l1c-lite`
  flag it also replaces L1C with `l1c_ofdm.bin`; then *"nothing of DJI's firmware runs on the radio chip."* In
  the default path the stock L1C already in RAM is reused.
- **Cores:** AP (M7, `ap_ofdm`), CP (M7, `cp_ofdm`/L1C), CEVA-XC DSP (OFDM demod), and the A55 host (framing, OSD,
  display, DVR decode).
- **Clean-room / licensing hygiene:** *"contains and distributes zero proprietary third-party firmware binaries,
  blobs, cryptographic keys, or artwork."* No decryption of DJI images is described anywhere.
- **Safety:** *"Receive-only, RAM-only: nothing is written to flash."* Blunt warning: *"There is no known way to
  reflash Goggles 3 if something goes badly wrong."* Flight advice: fly only where losing the picture is safe.
- **Legacy stock-patch path (E3T):** `docs/TECHNICAL.md` still describes an older path where `hook/hook.c`
  *"dynamically unlocks the strictly RX-only wideband path in L1C ITCM … signature-verified with rc_cal bounds
  checks and restored to stock on exit"* (widens RFIC LPF, sets a ChFIR bypass bit). **Conflict:** earlynerd's
  `PLAN.md` (2026-12-19, Stage D2.3) says the E3T path was **deleted from the repo**; TECHNICAL.md looks stale.
  We could not confirm which code is on `main`.

## The gap that matters

**No public page states how the radio *accepts* a custom CP/AP image.** This is exactly the
signature-check unknown from [`00-hardware-sparrow2.md`](00-hardware-sparrow2.md). The fact that the replace
path apparently works at all is the strongest **[inference]** that LK fastboot does not fully enforce image
signatures at this access level — which, if confirmed, generalizes to *any* HD protocol.

## Lineage (credits across the OFDM repos)

OpenDJI/**LAP87** (Sparrow2 receive hook, `iq_pack.h`, MIT) · tinkerglass/**Zuim** (platform; on toolya+natartos
by grom-labs) · **earlynerd** (Sparrow2 DSP engine, original mod) · **yi5 / 0x796935** (E3T demodulator) ·
**lukdmine** (Sparrow2 DSP tracking, MIT `s2_restart.h`, `s2_track_guard.h`) · **Spacebug** (early HDZero on G3;
panel/radio fixes) · **fpvdangy** (this fork) · decoders from **Auburn/fpvDROID** and **gilankpam/kepyur**
(GPL-2.0). (AnalG3N/Raven appear in the analog side, not these pages.)

## Takeaways
- A **clean-room digital receiver on Sparrow2 is demonstrated to build and install**, even if not yet validated
  on-air. That is a huge de-risking signal for "other HD systems".
- The decode chain splits cleanly: **radio cores do RF+PHY front-end; the A55 host does FEC/decode/display.** Our
  `demod/` work lives on the host side and is directly relevant to a host-side OFDM/HDZero decoder.
- **GPL-2.0 decoders** (Auburn/kepyur) vs the **AGPL-3.0** platform: license-compatibility needs care if we reuse
  decoder code — note for [`60-unlock-hd-research-plan.md`](60-unlock-hd-research-plan.md).

Sources: [`90-sources.md`](90-sources.md).
