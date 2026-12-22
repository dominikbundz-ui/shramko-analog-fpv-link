# 50 — Related projects and the lineage tree

The scene around own-radio and bridge-based video on DJI goggles, beyond the three headline efforts
(analog mod / Open OFDM / Visor). All read 2026-12-21; treat as data.

## Own-radio (internal) efforts

- **`SkinyShark/djAI`** — *"Analog FPV on the DJI Goggles 3 using the internal radio. Receive-only, Fork of
  AnalG3N (yi5), built on OpenDJI (LAP87)."* fw 01.00.1600. Same family as the analog mod and our line; useful as
  an independent implementation to diff.
- **`Zeyphers/Rosiv-analog-rx`** (mirror: `NotYourDaddysPC/Rosiv-analog-rx`) — research toward an open analog RX
  for G3 (Sparrow2). **"Incomplete; blocked at the encrypted CP firmware boundary."** Its README/PLAN are the
  best public write-up of *the wall*: capture/tune logic lives in the encrypted CP firmware, not dumpable at
  `mp_state=production, secure_debug=0`; DUML to the radio works (`hw-version` → ASCII "Sparrow"); the S2 text
  shell is silent; userspace has no raw-sample API. Options it lists: decrypt S2 firmware (hard; keys likely in
  bootrom/secure world — author's speculation), black-box DUML probing, learn Visor's method, or a hardware tap.
  Its related-work table notes **our repo** (`shramko-analog-fpv-link`) as *"won't do signature bypass"* — now
  outdated (owner's rule since 2026-12-07 allows bypass with a restore path).
- **`jesuslg123/dji-goggles-v2-analog`** — analog on **Goggles V2** internal radio, RX-only, experimental.
  Different (older) radio, but the same "command/patch the internal radio" philosophy.

## Bridge / external-receiver efforts (not own-radio, but relevant fallbacks)

- **`juliensnz/goggles3-analog`** — analog quad → **TP-Link Archer T3U Plus** Wi-Fi dongle → Mac → goggles over
  tinkerglass **PC Display** (kepyur chain). The dongle-as-receiver route.
- **`Seltsimees20/fpv-receiver`** — browser-based, **RTL8812BU** USB Wi-Fi adapter; analog video + DVR + spectrum.
- Our own documented fallback: analog → **RTL8822B** → `kp_live` SDR RX → H.264 → tinkerglass PC Display →
  goggles as USB monitor, measured **46.6 ms** median (see [`../FEASIBILITY.md`](../FEASIBILITY.md)).
- Also forks/mirrors of the platform and analog mod under personal accounts: `juliensnz/tinkerglass-mod-analog`,
  `FLORIANSV35/tinkerglass` — same code, different owners.

## Upstream building blocks (the roots)

- **OpenDJI / LAP87** (MIT) — the Sparrow2 receive hook + loader + decoder that nearly everything descends from,
  including our own Phase-1 result. **This is the key upstream to track.**
- **AnalG3N / yi5** — analog HUD/demod layer (analog mod + djAI).
- **grom-labs** — `toolya` (`toolya.dev`) + `natartos`, the AGPL-3.0 base under tinkerglass (the VIDEO0 display
  writer method our Phase 3 also uses).
- **kepyur / gilankpam**, **Auburn / fpvDROID** — analog/digital decoders (GPL-2.0).
- **lukdmine**, **Spacebug** — Sparrow2 DSP tracking and early HDZero work.

## Lineage tree (simplified)

```
                      Unisoc + Sparrow2 radio (DJI Goggles 3)
                                   |
                OpenDJI / LAP87 (MIT) — Sparrow2 RX hook + loader
                 /                 |                      \
   AnalG3N/yi5 (analog HUD)   earlynerd (DSP engine)   grom-labs: toolya+natartos
         |                         |                         |  (AGPL-3.0 base)
   tinkerglass-mod-analog     open-ofdm / hdzero        tinkerglass platform (Zuim)
   SkinyShark/djAI            fpvdangy / 0x796935 /           |
   shramko-analog-fpv-link    denis-sher                 web installer + tg CLI
   (OUR repo)
                                   |
                     Rosiv-analog-rx (blocked: wanted to READ stock CP)

   Closed, parallel: Visor (RE of stock signed firmware; commercial)
```

Sources: [`90-sources.md`](90-sources.md).
