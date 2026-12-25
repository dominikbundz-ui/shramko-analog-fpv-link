# 10 — tinkerglass (the mod platform)

`tinkerglass` is the open mod platform that most of the own-radio video mods ship on. The analog mod, the Open
OFDM mods and the HDZero fork are all **tinkerglass mods**. Understanding the platform is prerequisite to
reusing or extending any of them.

- Repo (canonical): `tinkerglass-org/tinkerglass` — *"Mod platform for DJI Goggles 3: on-device runtime, mods,
  static web installer and dev CLI"*, AGPL-3.0-or-later. ~291★, 65 forks, ~1200 commits (read 2026-12-21).
  Codeberg mirror: `codeberg.org/tinkerglass`.
- Site/installer: `https://tinkerglass.org` and `https://dev.tinkerglass.org` (web installer over USB-C from
  Chrome/Edge, no account; Windows needs a one-time WinUSB/Zadig step; iPhone/iPad unsupported).
- **Community Discord: `https://discord.gg/VDQUHDF6An`** (the only invite found; linked from the site, the repo
  README and NOTICE). Also GitHub Issues/Discussions. **No Reddit presence found** in anything we read.
- npm CLI: `npm i -g tinkerglass` (Node 24+, needs `adb`).
- Firmware support: Goggles 3 **01.00.1600**; **experimental** N3 **01.00.0900**.
- Lineage/credit (NOTICE): copyright **Zuim**; built on two AGPL-3.0 projects by **grom-labs** — **toolya**
  (`https://toolya.dev`) and **natartos**. toolya's attribution must be kept in the CLI `--version` / web footer.

## On-device runtime architecture (from `docs/architecture.md`)

- **Languages:** on-device runtime (`tgd`, loader, core services) in **C**; mods in **C**, each in its own git
  repo; host core + `tg` CLI in **TypeScript**; web installer in **SvelteKit**.
- **On-device layout:** `/vendor/tinkerglass/` holds `boot.rc`, a `current` symlink to `v<ver>-<id>/`, and inside
  it `index`, `menu`, `settings`, `manifests/<id>.json`, `bin/tgd`, `lib/loader.so` (the only always-preloaded
  library), `core/display.so`, `core/menu.so`, `core/bin/tinkerglass_hub`, and `mods/<id>/`. User state lives in
  `/data/tinkerglass/` (`config/`, `data/`, `state/`, `log/`, `run/`, `tmp/`).
- **How a mod runs:** `loader.so` is **LD_PRELOAD**ed into the stock UI process **`dji_glasses`**. `tgd` is the
  launcher/supervisor. A start counts healthy at **35 s**; on failure it **falls back to the stock menu** and the
  crash handler names the suspect mod. Core modules: `core.display` (overlay, GUI lease, key filter, status
  pills), `core.menu` (More-menu entries from mod manifests), `core.settings`, `core.hub`. Apps run as separate
  processes started by `core.menu`. Shared hardware (e.g. head IMU) goes through `tinkerglass_hub`
  (`run/hub/hub.sock`, SDK header `tg_hub.h`).
- **Install flow:** `check → prepare → upload → commit (tgd commit — the only step that writes /vendor) → USB
  mode → start → health → tgd settle | tgd revert`. **Nothing in `/system` is modified.** Note: `commit` *does*
  write `/vendor` (the platform install), which is persistent — distinct from a mod's own RAM-only radio payload.
- **Dev CLI `tg`** (over USB libusb or ADB): `tg doctor|adb|install|web|status|logs|boot on|screencast` and
  `tg dev push|shell|snap|key|open|proto|build|pack|test`. Build commands need a source checkout; run with
  `pnpm tg <command>`.
- **Contract files:** `contract/tinkerglass-control.proto` (nanopb on device, ts-proto host, prost in
  eyepiece-pc), `contract/firmware.json` (firmware matrix), `contract/device.json` (paths, labels, limits, USB
  descriptors). Protocol versions freeze once tagged.

## Mods currently listed on tinkerglass.org/mods

Aircraft List 1.1.2 · **Analog FPV (BETA 0.3.2, G3 01.00.1600 only)** · Background 4.5.1 · Network (BETA) 0.3.0 ·
OSD Fonts 0.4.0 · PC Display 0.5.0 · Screen Cast (BETA) 0.4.0 · Sounds 1.3.0.

> Note: the catalog lists Analog as **0.3.2** while the `tinkerglass-mod-analog` repo's `mod.json` says **0.8.1
> / maturity "stable"** — the catalog entry looks behind the repo. Treat the repo's `mod.json` as authoritative.

## Why this matters for us

The platform gives a **safe, reboot-reversible delivery channel** (LD_PRELOAD overlay + RAM radio payload +
automatic revert-on-failure) that matches our device-safety invariants. If we unlock a new HD receiver, shipping
it *as a tinkerglass mod* inherits that safety net rather than reinventing it. The persistent part is only the
platform's `/vendor/tinkerglass/` install; the radio code itself stays in RAM.

Sources: [`90-sources.md`](90-sources.md).
