# 40 — Visor (the closed / commercial own-radio mod)

**Visor** is the closed-source, paid plugin platform that first *demonstrated and released* analog (and custom
OSD / sim display) on the Goggles 3 using the goggles' own radio. It is not open, so we read it only through
press coverage and our own `FEASIBILITY.md` — but it is the performance yardstick and the proof that the
internal route is viable.

## What it is (from press: Oscar Liang, unmanned.tech, Dronecamps)

- Developers **reprogrammed the goggles' existing radio hardware** to receive/decode conventional analog FPV via
  software-defined radio — **no external receiver**. Same internal-radio idea as the open mods.
- **Firmware lock:** Goggles 3 on **v01.00.1600 only**. N3/Goggles 2/Integra/V2/older not supported. DJI firmware
  updates can break it.
- **Analog features:** native feed, **56-channel** support incl. Raceband; DVR records full frame rate but is
  **choppy/weak** per review **[unverified]**.
- **Latency:** reviewed at **~20 ms average glass-to-glass, 8–12 ms lows** — i.e. inside the analog-goggles class
  and far better than the external-dongle fallback (~47 ms) **[unverified, third-party half-frame method]**.
- **Install:** official Visor site + companion app; closed beta for analog. Pricing reports are inconsistent
  (a ~$10 custom-OSD plugin, a ~$20 sim-display plugin, ~$80 for analog) — **verify current status before buying.**
- **Other Visor mods** mentioned: custom OSD, 60 Mbps USB, fewer padlocks (the "Visor mod" coverage on
  unmanned.tech).

## Method (what we can infer about *how*)

Our `FEASIBILITY.md` records the key nuance: Visor's published method is **root + reverse-engineering the
existing, already-signed SDR firmware, then decoding in software**. That is the single most important datapoint
for scope: it means the practical wall on the internal route is **private knowledge of the command contract**
(how to command stock Sparrow2 into analog RX), **not** the signature check. Visor did **not** need to load its
own unsigned modem firmware — it drove DJI's own, already-signed firmware.

This is the opposite end of the spectrum from the Open OFDM branch:
- **Visor:** keep DJI's radio firmware, *command/RE* it into delivering analog → closed knowledge.
- **Open OFDM:** *replace* DJI's radio firmware with clean-room code → open, but depends on the image-acceptance
  unknown.
- **Our line / analog mod:** *patch* the decrypted stock image in RAM via the OpenDJI hook → open, proven on real
  goggles.

## Why it matters for us
- It sets the **latency bar** (~20 ms) that the internal route must stay near to be worth it vs analog goggles.
- It proves **the business/analog case is real** and that DJI's stock, signed firmware can be driven to do this —
  useful leverage for the *command-contract* approach, independent of the firmware-replacement approach.
- Being closed, it is a **black box to learn from by behaviour** (what channels, what it writes, timing), not a
  source to copy. Any behavioural study must still obey our device-safety invariants.

Sources: [`90-sources.md`](90-sources.md) and [`../FEASIBILITY.md`](../FEASIBILITY.md).
