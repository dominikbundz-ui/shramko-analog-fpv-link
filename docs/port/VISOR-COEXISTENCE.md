# Can our mod run on goggles that already have Visor Analog installed?

Research only, 18 December 2026. Nothing was run on any goggles. This answers a specific case: the owner's
DJI Goggles 3 are on firmware **01.00.1600** with the closed, paid **Visor Analog** plugin installed (Tinkerglass is
*not* installed). The question is whether our mod (and the read-only checks in
[FW-1400-1600-HOOKS.md §4](FW-1400-1600-HOOKS.md), draft PR #4) can run alongside Visor, whether Visor must be
removed first, and how to remove it safely.

## Verdict

**Visor almost certainly has to be removed, and stock DJI firmware reflashed, before our mod — or even our read-only
recon — can run.** Two first-hand install reports and the mod's own behaviour say that while Visor is installed it
**closes root/ADB access to other parties** and **locks out DJI Assistant 2**, and it **refuses to install over any
other mod**. Our mod needs a root shell to do anything, including the §4 checks (`getprop`, `cat /cali/...`,
`md5sum /vendor/...`). If Visor holds root shut, we cannot get that shell. So:

- **The §4 read-only checks cannot be done "through Visor's access."** Visor exposes no shell to us; it is a closed
  product with a private method. The checks need our own root, which Visor blocks. They become possible only after
  Visor is removed and we re-establish root on stock firmware (our mod's own root method, untested on 1600 — see
  PR #4 §5).
- **Removal is supported but metered.** Visor is removed from its website (**Device Management → Remove**), which
  spends **one of four** install/uninstall credits; after four you need the Visor developers' permission via a
  Discord ticket. A *full* return to stock is a DJI factory reset followed by reinstalling official DJI firmware
  (one reviewer: twice) in DJI Assistant 2. Warranty restoration is **not** guaranteed.
- **Do not try to run both at once.** Both Visor and our mod drive the same Sparrow2 radio and the same analog
  receive path. Even if root were somehow shared, two hooks on one radio is an unsupported, likely-bricking
  combination, and Visor's licence disclaims exactly this.

Everything about Visor's *internals* below is **unverified**: Visor keeps its method private (reportedly so DJI has
less to patch), and we did not inspect its software. The compatibility conclusion rests on observable, documented
behaviour, not on what Visor changes inside the goggles.

## 1. What Visor is, and what it changes (what is known vs. not)

| Fact | Source | Confidence |
|---|---|---|
| Closed, proprietary, paid plugin store; Analog VRX plugin ~$60 first pair / $50 each additional, beta | [visor.technology store](https://visor.technology/); [unmanned.tech, 2026-11-26](https://blog.unmanned.tech/dji-goggles-3-visor-mod-osd-usb/); [Oscar Liang review, 4 Dec 2026](https://oscarliang.com/dji-goggles-3-visor-analog-review/) | High (vendor + reviews) |
| Requires goggles firmware **01.00.1600** | vendor site; unmanned.tech; Oscar Liang | High |
| Installed from a desktop **Visor Companion** app (Windows / Apple-silicon macOS) over USB; needs DJI Assistant 2 for the USB driver and to reach 01.00.1600 first; needs Visor's **online approval** per install | [visor.technology](https://visor.technology/); [Oscar Liang hack writeup, 4 Dec 2026](https://oscarliang.com/dji-goggles-3-visor-analog-hack/) | High |
| It is a **firmware hack**: it "modifies the software environment of your goggles", survives reboot, runs on stock **already-signed** firmware using the goggles' **own radio and antennas** (no extra hardware), and decodes analog **in software** | [Visor Terms v2026-12-10](https://visor.technology/terms/); Oscar Liang; [IntoFPV, SnowLeopardFPV, SnowLeopardFPV](https://intofpv.com/t-dji-goggles-3-on-analog?page=2) | High that it is root-based and software-decoded; **method itself undisclosed** |
| **Which DJI files/services it changes: not disclosed.** Whether it loads its own `za530_pro` images or patches DJI's in place: **not disclosed** | unmanned.tech ("Changes a DJI file: not disclosed"); Oscar Liang ("doesn't know exactly what has been modified") | **Unknown** |
| Analog DVR is recorded as unprocessed ~240p and needs Visor's own DVR Decoder to become 480p60 — i.e. a Visor-specific software pipeline, not a standard file | [IntoFPV, SnowLeopardFPV, 12 Dec 2026 20:13](https://intofpv.com/t-dji-goggles-3-on-analog?page=3) | Medium (one first-hand user) |
| Latency reviewed at ~20 ms average (8–12 ms lows claimed), beta | Oscar Liang; unmanned.tech | Medium (third-party, beta) |

**What this means for us:** because Visor runs on the *existing signed* radio firmware and decodes in software, it is
the same broad route our project targets (Route B in [FEASIBILITY.md](../FEASIBILITY.md)). That makes it a
functional *rival*, not a layer we can sit on top of. Nothing in any source suggests Visor exposes an API, a shell,
or a file interface that a second mod could use.

## 2. Why Visor blocks our mod while it is installed

The decisive evidence is two first-hand accounts on IntoFPV (one installer, SeismicCWave, and SnowLeopardFPV
relaying the install constraints), plus the vendor terms:

- **Root/ADB is closed to others.** "the Visor mod locks down your G3 goggles"; "it closes/locks out ADB root access
  to other parties" ([SnowLeopardFPV, 12 Dec 2026 13:08](https://intofpv.com/t-dji-goggles-3-on-analog?page=2)).
- **DJI Assistant 2 is locked out while Visor is installed** ("While the Visor mod is installed they also lock you
  out of the DJI Assistant 2", same post).
- **Visor refuses to install over other mods** ("it will refuse to install until you've uninstalled all those other
  mods first", same post); the vendor and unmanned.tech say the same in reverse — if other mods are present, do a
  factory reset and reflash DJI firmware *before* installing Visor.
- Vendor terms disclaim any mixed configuration: Visor makes "no promise for unsupported combinations of hardware,
  firmware, plugins, or other modifications" and is not responsible for failures caused by third-party changes
  ([Terms v2026-12-10, "Intended use" / "Responsibility for loss"](https://visor.technology/terms/)).

Our mod cannot work around a closed root. Every operation we have — bring-up, the hook, and the §4 read-only probe —
starts from a root shell. If Visor keeps root shut to other parties, there is no entry point for our code.

> **Flag (unverified):** "locks out ADB root access to other parties" is one experienced community member's
> description, not something we confirmed on hardware, and the exact mechanism is unknown. It is consistent across
> the vendor's "refuse to install over other mods" stance and the reviewers' "factory-reset-first" instructions, so
> we treat it as the working assumption. If, on the owner's unit, a root shell *is* reachable with Visor installed,
> §4 could in principle be attempted — but see §4 on why the result would still be ambiguous.

## 3. Removing Visor and returning to stock (safe path)

Order of operations for the owner's unit, least destructive first. **Removal is the owner's call; it is not
reversible for free (it spends a credit) and carries brick risk per Visor's own terms.**

1. **Remove the Visor plugins, then Visor itself, from the Visor website.** The site's **Device Management → Remove**
   (the "Remove Visor" dialog) removes Visor and its plugins from the goggles; account registrations are kept, and a
   later reinstall "may need a new approval" ([visor.technology](https://visor.technology/); [Oscar Liang
   review](https://oscarliang.com/dji-goggles-3-visor-analog-review/)).
   - **Credit cost:** each uninstall "burns another of your 4 install/uninstall credits"; after four you must ask the
     Visor developers' permission via a Discord ticket ([SnowLeopardFPV, 13 Dec 2026 00:28 and 12 Dec 2026
     20:00](https://intofpv.com/t-dji-goggles-3-on-analog?page=3)). **Check how many credits remain before removing.**
   - Removing software "does not automatically release an assigned token for another device", and uninstalling "may
     not restore eligibility" for warranty ([Terms v2026-12-10](https://visor.technology/terms/)).
2. **Factory reset the goggles** from the goggles menu, then **reinstall official DJI firmware with DJI Assistant 2**
   to return to a clean 01.00.1600. Oscar Liang's writeup says the Visor developers recommend reinstalling official
   DJI firmware **twice** for a full software restore; he adds there is **no guarantee this restores warranty**
   ([Oscar Liang review](https://oscarliang.com/dji-goggles-3-visor-analog-review/)).
3. **Confirm DJI Assistant 2 works again and the goggles are on stock 01.00.1600** before any of our work. Once
   Visor is gone, DJI Assistant 2 is no longer locked out.
4. **Only then** establish our own root and run the §4 read-only checks, then (separately, and only on the owner's
   go-ahead) bring-up.

> **Flags:**
> - There is **no published offline uninstall tool**; removal depends on Visor's online service. One community member
>   explicitly wished for an offline uninstaller (citing the BLHeli_32 precedent) and treats the online-only path as
>   a risk ([SnowLeopardFPV, 13 Dec 2026 00:28](https://intofpv.com/t-dji-goggles-3-on-analog?page=3)). If Visor's
>   service were to disappear, the terms promise ≥90 days' notice and say closure does not revoke a licence, but they
>   do **not** promise an offline removal method.
> - Whether a 1600 unit can be reflashed/returned cleanly is reported by reviewers but **not verified by us**, and it
>   is the same open question as our own "can a 1600 unit go back" note in [PR #4 §5](FW-1400-1600-HOOKS.md).

## 4. The PR #4 §4 read-only checks under Visor

The §4 checks are: `getprop ro.build.display.id` (expect build 38460), `cat /cali/sdr/nvram/pigeon_current_type`
(expect `za530_pro`), and `md5sum` of the `za530_pro` images vs OpenDJI's 1600 set.

- **Through Visor's access: not possible.** Visor gives us no shell; it closes root to other parties (§2). There is
  no Visor command, file, or API in any source that would run these for us.
- **Even with a shell, the MD5 result would be ambiguous while Visor is installed.** If Visor patches the Sparrow2
  images in place (which is *one* undisclosed possibility — we do not know whether it patches or side-loads), then
  the on-disk `za530_pro` MD5s could differ from OpenDJI's stock 1600 values **because of Visor**, not because the
  owner's unit is a different sub-build. A mismatch would be uninterpretable. The build id and `pigeon_current_type`
  reads are less likely to be perturbed, but still can't be trusted to describe *stock* state while a firmware mod is
  live.
- **Correct sequence:** run §4 **after** removing Visor and reflashing stock 01.00.1600 (§3). Then the MD5s are a
  clean test of whether the owner's stock images equal the set Tinkerglass/OpenDJI validated, exactly as §4 intends.

So PR #4 §4 stands unchanged; the only addition is a precondition: **do it on a de-Visored, stock unit.**

## 5. Open questions / unverified

- Visor's actual root method, the files/services it changes, and whether it patches or side-loads the radio images:
  **all undisclosed and unverified.** Everything in §1 marked "not disclosed" is a known gap, not a settled fact.
- "Locks out ADB root to other parties" and "locks out DJI Assistant 2" are first-hand community reports (IntoFPV,
  12–13 Dec 2026), not our measurements. They are the load-bearing claims for the verdict; if they are wrong on the
  owner's firmware, the conflict analysis would need revisiting (but the "both hook the same radio" objection and the
  licence disclaimer remain).
- Remaining uninstall credits on the owner's account are unknown and must be checked on the Visor site before removal.
- Whether a 1600 G3 reflashes cleanly to stock, and whether warranty survives, are reported by reviewers but not
  verified by us.
- Open-source alternatives to removing-then-using-ours exist and are relevant context: **Tinkerglass** (AGPL, the
  project we are porting from) is removable "with zero tie-in" to its developers and its analog mod is reported as
  comparable to Visor's; a newer mod, **Raven**, reportedly runs on top of Tinkerglass
  ([SnowLeopardFPV, 13 Dec 2026 14:11](https://intofpv.com/t-dji-goggles-3-on-analog?page=3)). These are
  community claims, listed for completeness, not evaluated here.

## Sources

Primary/first-hand:
- Visor Terms and Software Licence, v2026-12-10 — https://visor.technology/terms/
- visor.technology store / Companion / Device-Management UI (read 18 Dec 2026) — https://visor.technology/
- Oscar Liang, "Visor Analog Plugin Review & Tutorial" (4 Dec 2026, updated 10 Dec) — https://oscarliang.com/dji-goggles-3-visor-analog-review/
- Oscar Liang, "DJI Goggles 3 Hacked to Support Analog FPV" (4 Dec 2026) — https://oscarliang.com/dji-goggles-3-visor-analog-hack/
- IntoFPV "DJI Goggles 3 on Analog" thread, first-hand install reports by SeismicCWave and SnowLeopardFPV (12–13 Dec 2026) — https://intofpv.com/t-dji-goggles-3-on-analog?page=2 and ?page=3

Secondary:
- unmanned.tech, "DJI Goggles 3 Visor Mod Explained" (26 Nov 2026) — https://blog.unmanned.tech/dji-goggles-3-visor-mod-osd-usb/
- FPV Know-It-All (Joshua Bardwell), "Analog on DJI Goggles 3 … Info Brief" — https://www.fpvknowitall.com/dji-goggles-3-analog-mods-info-brief/

Our repo: [FW-1400-1600-HOOKS.md](FW-1400-1600-HOOKS.md) (draft PR #4), [FEASIBILITY.md](../FEASIBILITY.md).

All third-party latency and behaviour figures are the authors' own; we did not measure them. All Visor internals are
undisclosed by the vendor and unverified by us.
