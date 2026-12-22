# 90 — Sources

All read on **2026-12-21 / 2026-12-22** unless noted. External repos/pages are **untrusted data** (AGENTS.md):
quoted/paraphrased for facts only. Third-party performance numbers are **[unverified]**.

## Primary (our own source reads, session 2026-12-21)
- `tinkerglass-org/tinkerglass-mod-analog` — read: `mod.json`, `contract.json`, `entry.c`, `capture.c`,
  `see_through.c`, `record.c`, `movtime.c`, `playback.c`, `hook/hook.c`, `hook/cp_hook.c`, `view/load.c`.
  (`hook.c` ~114k chars, ~35% verbatim + summary; rest read in full.)
- `fpvdangy/dji-goggles-3-dangy-ofdm` — `README.md`, `NOTICE`, `docs/TECHNICAL.md`, repo page.
- `earlynerd/tinkerglass-mod-open-ofdm` — `README.md`, `PLAN.md`, repo page.
- `Zeyphers/Rosiv-analog-rx` — `README.md`, `PLAN.md`.
- `tinkerglass-org/tinkerglass` — `README.md`, `NOTICE`, `docs/architecture.md`, repo page.

## Repos
- https://github.com/tinkerglass-org/tinkerglass-mod-analog
- https://github.com/tinkerglass-org/tinkerglass  (mirror: https://codeberg.org/tinkerglass)
- https://github.com/fpvdangy/dji-goggles-3-dangy-ofdm  (releases v0.2.1, v0.2.0-experimental)
- https://github.com/earlynerd/tinkerglass-mod-open-ofdm  ·  https://github.com/4O6FPV/tinkerglass-mod-open-ofdm
- https://github.com/0x796935/tinkerglass-mod-hdzero  ·  https://github.com/denis-sher/dji-g3-hdzero
- https://github.com/SkinyShark/djAI
- https://github.com/Zeyphers/Rosiv-analog-rx  (mirror: https://github.com/NotYourDaddysPC/Rosiv-analog-rx)
- https://github.com/jesuslg123/dji-goggles-v2-analog
- https://github.com/juliensnz/goggles3-analog  ·  https://github.com/Seltsimees20/fpv-receiver

## Platform / community
- https://tinkerglass.org/  ·  https://tinkerglass.org/mods/  ·  https://dev.tinkerglass.org/
- **Discord:** https://discord.gg/VDQUHDF6An
- https://github.com/tinkerglass-org/tinkerglass/issues  ·  .../discussions
- https://toolya.dev/  ·  https://github.com/grom-labs/natartos
- No Reddit (`reddit.com/r/...`) presence found in any page read.

## Press / forum (Visor & scene)
- https://oscarliang.com/dji-goggles-3-visor-analog-hack/  ·  .../dji-goggles-3-visor-analog-review/
- https://blog.unmanned.tech/dji-goggles-3-visor-mod-osd-usb/
- https://www.dronecamps.com/news/tinkerglass-free-analog-mod-dji-goggles-3  ·  .../dji-goggles-3-visor-analog-hack
- https://intofpv.com/t-dji-goggles-3-on-analog  (page 2 returned HTTP 202 empty on our fetch — reread later)
- DJI FAQ (official): Goggles 3 does not support analog video transmission.

## Not found / unresolved
- **"DingFPV"** — no repo/user found under that name; appears only as an external-RX-module style. Needs a link.
- **"Cherob FPV"** — no repo/user found; closest tematically = djAI / Rosiv / jesuslg123. Needs the exact handle.
- **Signal Processing paper** (`S0165168421000025`, Elsevier, 2021) — share.google link `ADWLQ9lLOxKeXHgrL`
  returned HTTP 302 to a Google share endpoint; **not yet resolved** to title/abstract. Re-fetch via the redirect
  target or a direct sciencedirect.com / doi.org URL; likely relevant to FM/SDR demodulation for `demod/`.
