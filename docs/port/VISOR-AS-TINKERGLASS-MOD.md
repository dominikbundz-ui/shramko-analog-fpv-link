# Can Visor become one selectable mod inside Tinkerglass, without the two colliding?

Research only, 26 December 2026. Nothing was run on any goggles, and the Visor software was not inspected
(project rule: no reverse engineering of the Visor binary). Owner's setup: DJI Goggles 3 on firmware **01.00.1600**
with Visor + its Analog plugin installed, Tinkerglass not installed. Builds on the coexistence study in draft
PR #10 (`docs/port/VISOR-COEXISTENCE.md`), which answered "can our mod run next to Visor"; this document answers the
platform question: can Tinkerglass load, select and switch Visor like any other mod.

Tinkerglass sources read (all public repos of `tinkerglass-org` reachable anonymously; the org listing itself is not):

| Repo | Commit read | Date |
|---|---|---|
| [tinkerglass](https://github.com/tinkerglass-org/tinkerglass) (platform: `tgd`, loader, host, web app, contract) | `965db8e` | 2026-12-24 |
| [tinkerglass-mod-analog](https://github.com/tinkerglass-org/tinkerglass-mod-analog) | `bae86d2` (v0.9.0) | 2026-12-24 |
| [tinkerglass-mods](https://github.com/tinkerglass-org/tinkerglass-mods) (marketplace review) | `e5d03af` | 2026-12-24 |
| [tinkerglass-mod-template](https://github.com/tinkerglass-org/tinkerglass-mod-template) | `13322b2` | 2026-12-21 |
| [.github](https://github.com/tinkerglass-org/.github) | `72302d4` | 2026-12-24 |

## Verdict

**No.** Visor cannot be made into a Tinkerglass mod, and the two cannot be installed side by side with a switch
between them. This is not one missing feature; it fails at five independent points, three of them in Tinkerglass's
own code (verified), two on Visor's side (vendor terms and user reports).

What **does** work is the pattern the user is really after, "pick one of several video modes from the goggles' menu
without them fighting", but only between **open Tinkerglass mods**. Tinkerglass already does exactly that for
radio mods: Analog and OpenOFDM each add a row to DJI's *Select Aircraft* menu next to O4 and hand the Sparrow2
radio back and forth (§3). Visor can only be used **instead of** Tinkerglass, switched by uninstalling one and
installing the other (§4).

## 1. How Tinkerglass loads and selects mods (verified in source)

- **Boot:** one fixed command line in DJI's `/cache/upgrade_test/UP_INFO_BLK_UP_TEST_SAVED_CMD` makes init parse
  `/vendor/tinkerglass/boot.rc` (`ctl.loadrc`). Verified only on 01.00.1600
  ([contract/firmware.json](https://github.com/tinkerglass-org/tinkerglass/blob/965db8e/contract/firmware.json), `boot_start_note`).
- **Process model:** `tgd` stops the stock UI and starts DJI's own `dji_glasses` again as its child with
  `LD_PRELOAD=loader.so`; every mod library is preloaded into that one process; programs run as children
  ([docs/architecture.md](https://github.com/tinkerglass-org/tinkerglass/blob/965db8e/docs/architecture.md), "Processes and SELinux domains").
- **Mod = signed release archive built from source** (`tinkerglass-mod.zip`, `mod.json` schema 3, compiled by the
  NDK against `tg.h`, entry point `tg_mod_init`). Marketplace trust needs a build-provenance attestation from the
  mod's own GitHub repo, and maintainer review of the source
  ([docs/mods.md](https://github.com/tinkerglass-org/tinkerglass/blob/965db8e/docs/mods.md);
  [tinkerglass-mods README](https://github.com/tinkerglass-org/tinkerglass-mods/blob/e5d03af/README.md)).
- **Selection:** at install time the user ticks mods; the planner refuses two mods that declare each other in
  `conflicts` ("`<id>` conflicts with `<other>`; choose one",
  [host/core/src/plan.ts](https://github.com/tinkerglass-org/tinkerglass/blob/965db8e/host/core/src/plan.ts) l.40-56).
  At run time a mod switches itself through its own menu rows and settings.
- **Shared hardware** with room for one user belongs to the hub (`core.hub`); the radio itself is shared by
  convention between radio mods (§3), not by a platform lock.

## 2. Where Visor collides (five blockers)

| # | Blocker | Side | Evidence | Confidence |
|---|---|---|---|---|
| 1 | **Tinkerglass refuses to install while another mod framework is active.** Before writing anything, both install backends run `assertNoOtherMods()`: it scans `/vendor` root for foreign `.so/.rc/.sh/.json`, `/vendor/etc/init`, `/vendor/lib{,64}` shims and `.bak/.orig` copies, `gps.default.so`, boot properties, a foreign `/cache/upgrade_test` trigger and processes, and throws "Refusing to install: another mod or leftover shim was detected". By design it **never removes another mod's files**. | TG | [host/core/src/other-mods.ts](https://github.com/tinkerglass-org/tinkerglass/blob/965db8e/host/core/src/other-mods.ts); called in `install.ts` l.267 and `flatbackend.ts` l.112; architecture.md "Other mods"; web app risk dialog "removing other mods first" (CHANGELOG) | **Verified** (code). Visor is not in the known-path list; whether its files trip a generic rule is **unknown** (its file layout is undisclosed). |
| 2 | **Tinkerglass needs ADB, Visor closes it.** The web app and `tg` enable ADB over DUML (`adb_cmd_id` 100) and do everything through it; Visor reportedly closes ADB/root to other parties and locks out DJI Assistant 2 while installed. | both | TG: `contract/firmware.json`. Visor: first-hand reports summarised by [Oscar Liang, Tinkerglass article](https://oscarliang.com/tinkerglass-mod-dji-goggles-3/) ("installing Visor blocks other third-party mods and prevents access to DJI Assistant 2") and PR #10 §2 (IntoFPV, 12 Dec 2026) | TG side verified; Visor side **user reports**, not vendor-confirmed |
| 3 | **A Tinkerglass mod must be source built and attested; Visor is a closed, paid, per-device-activated binary.** Wrapping it would mean redistributing it (forbidden: "Do not redistribute paid packages or access credentials") and bypassing its online activation, and building a shim around an undocumented binary is reverse engineering, which this project does not do. | both | [Visor Terms v2026-12-10](https://visor.technology/terms/) ("A plugin token normally allows that plugin to be assigned to one eligible pair of goggles"; "Online services are needed for … approval, delivery and managed installation"); TG docs/mods.md | Verified (terms + TG docs) |
| 4 | **Both are whole platforms owning the same two places: the UI process and the radio.** Tinkerglass restarts `dji_glasses` under its own supervisor with its preload; Visor "modifies the software environment of your goggles" and has its own plugin store (Analog, simulator, OSD fonts). Both run analog by taking over the Sparrow2 radio with their own receive code. Two supervisors fighting over one `dji_glasses` and one radio is the classic soft-brick case Tinkerglass's health checks fall back from. | both | TG architecture.md; mod-analog `mod.json` capabilities ("restarts the goggles' O4 radio with a small receive program in its RAM"); Visor terms; [Oscar Liang Visor review](https://oscarliang.com/dji-goggles-3-visor-analog-review/) | TG verified; **how** Visor hooks UI/radio **unknown** |
| 5 | **Visor refuses to install over other mods** and requires a "clean software state" (factory reset + official firmware reinstalled, reviewer did it twice). | Visor | Oscar Liang Visor review; PR #10 §2 | Reviewer + user reports |

Possible single collision point not proven: the `/cache/upgrade_test` saved command holds **one** line. If Visor
also starts at boot through it, only one of the two can own it. Visor's boot method is undisclosed, so this is a
hypothesis, not a finding.

## 3. What "selectable modes without collision" looks like where it works

Inside Tinkerglass the problem is solved for open mods:

- **Analog** adds an `ANALOG` row to *Select Aircraft*; choosing an O4 aircraft restarts the radio with DJI's firmware,
  choosing ANALOG loads the receive program (mod-analog README, "Back to O4" step and "The radio").
- **OpenOFDM** ([earlynerd/tinkerglass-mod-open-ofdm](https://github.com/earlynerd/tinkerglass-mod-open-ofdm),
  v0.1.0; fork [fpvdangy/dji-goggles-3-dangy-ofdm](https://github.com/fpvdangy/dji-goggles-3-dangy-ofdm) v0.2.3) adds an
  `OPENOFDM` row and "passes through to existing menu wrappers so stock rows and other mods continue to work. Both mods
  share the radio; if Analog is active, pressing OPENOFDM only closes the menus" (its README; flagged there as **not yet
  tested on physical goggles**).
- Neither declares `conflicts` with the other; they cooperate through the menu, not a platform radio lock. A future
  radio mod (ours included) would join the same way.

So the menu the user imagines (O4 / ANALOG / OPENOFDM / …) is real, but every entry has to be an open Tinkerglass
mod. A Visor entry cannot be added to it.

## 4. Practical options for the owner

| Option | What it costs | Recommended |
|---|---|---|
| **Keep Visor only** (current decision, 18 Dec) | nothing; no Tinkerglass, no tests of our mod on these goggles | yes, while the decision stands |
| **Switch Visor → Tinkerglass** | Visor removal on its website (one of four install/uninstall credits, then Discord permission; "removing software does not automatically release an assigned token"), factory reset + official 01.00.1600 reflash, then Tinkerglass install (one click, **Try** = RAM only) | only if the owner decides to leave Visor |
| **Switch back Tinkerglass → Visor** | Tinkerglass Uninstall (one click, restores its files), then Visor's clean-state procedure and install; another credit | possible, but each round trip costs a Visor credit |
| Both at once / Visor as a TG mod | blocked (§2) | no |

**Firmware warning (new, 24 Dec 2026):** Tinkerglass warns not to update the Goggles 3 to **01.00.1700**, which is
"not supported yet" (commit [`965db8e`](https://github.com/tinkerglass-org/tinkerglass/commit/965db8e)). Visor's
compatibility with 01.00.1700 was not found in any source checked. Stay on 01.00.1600 either way.

## 5. Is there any route to both installed side by side?

Asked by the owner after the verdict above. Ranked from "works today" to "needs others".

**Nobody has done it.** Joshua Bardwell, comparing both for his review, wrote: "I can flash them back and forth
between Tinkerglass and Visor, but I can't run both at the same time", and bought a second pair of goggles for the
test; switching also means re-assigning the USB driver with Zadig each time, because "every time you plug the goggles
in, they put their own driver back" ([FPV Know-It-All, Dec 2026](https://www.fpvknowitall.com/visor-vs-tinkerglass-dji-goggles-3/);
[DroneXL, 25 Dec 2026](https://dronexl.co/2026/12/25/bardwell-visor-vs-tinkerglass-dji-goggles-3-analog-shootout/)).

| Route | Gets both installed? | What it takes | Verdict |
|---|---|---|---|
| A. Joint coexistence mode, Visor + Tinkerglass developers | **Yes, the only real route** | the five changes below, at least two of them inside Visor's closed code | possible only if Visor's developers want it; ask them |
| B. Our own Tinkerglass fork that skips the other-mod refusal | No | one line in `install.ts`, but ADB is still closed by Visor (blocker 2) and two supervisors would fight over `dji_glasses` and the radio blind, with no device test allowed | **rejected**: blind change with brick risk, against the owner's no-brick rule and the 18 Dec offline-only decision |
| C. Flash back and forth | No (one at a time) | Visor removal = one of four credits each time, factory reset + 01.00.1600 reflash, Zadig driver swap; Tinkerglass side is one click | works today, expensive in Visor credits |
| D. Second pair of goggles | Both, on two units | a second Goggles 3 kept on 01.00.1600 | what Bardwell did; simplest if the budget allows |

What route A would need (each item names who must change):

1. **ADB left open** while Visor is installed, or a Visor "developer mode" that allows it. *Visor.*
2. **Tinkerglass's other-mod scan recognises Visor** and allows a coexistence mode instead of refusing
   (`host/core/src/other-mods.ts`, `assertNoOtherMods` in `install.ts` and `flatbackend.ts`). *Tinkerglass, open; small.*
3. **One owner of the stock UI process.** Tinkerglass restarts `dji_glasses` with its own `LD_PRELOAD`; if Visor's
   code lives in that process too, one of them must load the other (for example Visor shipping as a Tinkerglass
   preload, or Tinkerglass's loader chaining Visor's). *Both; needs Visor's internals.*
4. **Radio hand-off.** A shared rule for who owns the Sparrow2 radio, like the ANALOG / OPENOFDM rows that hand the radio
   back to O4 (§3). *Both.*
5. **One boot start.** If both use DJI's single `/cache/upgrade_test` saved command (unverified for Visor), one must
   start the other. *Both.*

Visor's terms do not forbid this ("We do not promise compatibility with … other third-party modification"), and they
keep mandatory interoperability rights intact, but they promise nothing. Only Visor's developers can say yes to 1, 3, 4
and 5.

Draft question the owner can post (Visor Discord / support, and a Tinkerglass GitHub Discussion):

> Hi, I run Visor (Analog plugin) on DJI Goggles 3, firmware 01.00.1600, and I'd also like to use open Tinkerglass
> mods on the same unit. Today Tinkerglass refuses to install next to another mod framework and needs ADB, which Visor
> keeps closed. Would you consider a coexistence mode: ADB left open on request, a single owner of the `dji_glasses`
> process (for example Visor loading as a Tinkerglass preload or vice versa), and a radio hand-off between the two
> analog receivers, the way Tinkerglass's ANALOG and OPENOFDM rows already share the radio? I'm not asking for your
> source, only whether you'd be open to talking to the Tinkerglass maintainers about it.

## 6. What Visor gives that Tinkerglass does not, and what we built

The one independent side-by-side test (Bardwell, two Goggles 3, Visor 0.3.259 + analog 0.3.127 vs Tinkerglass 0.5.0 +
analog **0.6.0**, [FPV Know-It-All](https://www.fpvknowitall.com/visor-vs-tinkerglass-dji-goggles-3/)):

| Area | Result in that test | Since then in Tinkerglass analog (0.7.0 to 0.9.0, 19-24 Dec) |
|---|---|---|
| Latency, first pixel | Visor 11.69 ms, Tinkerglass 12.67 ms (HDZero Goggles 2: 8.72 ms) | v0.7.0 "cut about 2 ms between the antenna and the panel" (PR #30: USB-to-panel 2.10 → ~1.22 ms, radio 0.29 → 0.12 ms on the bench). **Not re-measured glass-to-glass**: on paper this covers the 0.98 ms gap |
| Breakup on a weak link | Visor "A+", Tinkerglass "A-": more breakup further out | v0.7.0 sync recovery, v0.8.0 calmer line syncs, a 4x-unrolled MRC loop on the radio's CP (v0.9.0). **Not re-tested in flight against Visor** |
| Interface, settings, themes, number of mods | Tinkerglass better | — |
| Channel scan / spectrum | Visor has scanner + spectrum readout | Tinkerglass analog has band search, channel matrix and spectrum (README, screenshots) |
| DVR | not compared | Tinkerglass records every field with DJI's recorder, 59.94/50 fps, no decoder app needed |
| Visor-only | camera picture-in-picture, mobile bitrate (paid plugins); smoother USB driver and screencast | not in Tinkerglass |
| Price | Tinkerglass free, Visor paid | — |

Bardwell's own conclusion: Tinkerglass is "95% of what Visor is in most ways"; Visor has "the absolute best analog
performance today".

**What we built:** [`tools/modeswitch`](../../tools/modeswitch/README.md), a switch manager that makes Visor and
Tinkerglass two selectable modes of one unit, the only form of "both" that works (§5). It plans every direction,
counts Visor removal credits, refuses any firmware but 01.00.1600, sets the right Windows USB driver for each mode,
and keeps a resumable journal. It never touches the goggles. 14 offline tests in `tests/test_modeswitch.py`.

## 7. Gaps

- Visor's file layout, boot method and radio hook are undisclosed; blockers 1, 4 and the `/cache` hypothesis rest on
  Tinkerglass's code plus Visor's published behaviour, not on Visor internals.
- Visor's ADB lock and install refusal come from users and reviewers, not from the vendor terms.
- Only public `tinkerglass-org` repos reachable by name were read; private repos (if any) and Discord were not.
- OpenOFDM's radio sharing with Analog is untested on hardware per its own README.
