# 60 — Research plan: unlocking other HD systems on DJI Goggles 3

**Goal of this file:** turn the proven analog result into a method for receiving **other video systems** on the
Goggles 3's own radio — primarily **HDZero / OpenOFDM**, and as stretch goals **DJI's own digital air units** and
**Walksnail Avatar**. This is a *research plan*, grounded in what the scene has already proven. It deliberately
contains **no exploit code** — it defines experiments and decision points, each obeying the device-safety
invariants in [`../../AGENTS.md`](../../AGENTS.md).

## The generalized method (why "unlock other HD" is now a structured problem)

Every own-radio system splits into two layers:

```
   [ Sparrow2 radio cores ]            [ Unisoc A55 host ]
   RF front-end + PHY/demod     --->   FEC/decode + framing + OSD + VIDEO0 display
   (AP/CP M7, CEVA-XC DSP, L1C)  USB   (analog_view / our demod / overlay)
```

Three ways to get the radio layer to do what we want, in increasing openness/risk:

| Approach | Who proved it | What it needs | Reversible |
|---|---|---|---|
| **A. Command stock firmware** | Visor (analog) | the private command contract to put Sparrow2 in the target RX mode | ✅ (RAM state) |
| **B. Patch decrypted stock in RAM** | OpenDJI / analog mod / our Phase 1 | a free ITCM slot + known patch points for the target mode; die decrypts stock for us | ✅ (volatile) |
| **C. Replace cores with clean-room images** | Open OFDM branch | own AP/CP/DSP images **+ the LK image-acceptance question answered** | ✅ (volatile, RAM-only) |

For a **new** protocol (HDZero, Walksnail, DJI digital) that the stock firmware doesn't implement, **A and B are
usually insufficient** — the stock radio simply has no code path for it. That pushes us to **C**, which is why
the one unknown below is the whole ballgame.

## The one unknown that gates everything: does LK fastboot verify image signatures?

From [`00-hardware-sparrow2.md`](00-hardware-sparrow2.md): the Open OFDM branch **replaces** AP/CP/DSP with
clean-room images in RAM and reports success building/installing — but **no public source states how the radio
accepts a non-DJI image.** Two worlds:

- **World A — LK does not enforce signatures at this access level.** Then arbitrary radio firmware loads, and
  receiving *any* HD system is "only" a (large) software problem: write the PHY/demod for the radio cores + the
  FEC/decoder for the host. This is the optimistic, and apparently likely **[inference]**, case.
- **World B — LK enforces signatures.** Then either the OFDM images are signed/accepted via an undocumented step,
  or the replace path doesn't truly run custom code and we're limited to A/B (command/patch) — which can't invent
  a new protocol. This would make new HD systems much harder.

**Research action #1 — determine which world we're in, read-only first.** On our goggles (`e3t_zv902`, fw
01.00.1600, build 32055), with a stock image already in the vault (we have all 12 Sparrow2 images per Phase 1):
1. Bring Sparrow2 into the LK fastboot console exactly as our OpenDJI path already does (proven, RAM-only).
2. **Observe, don't flash:** read LK's `fastboot` variables / help output; look for a `secure`/`unlock` var and
   whether `fastboot flash:` of a deliberately *trivially-altered* non-critical staged image is *accepted or
   rejected* — but do this only against a core we can fully restore by power-cycle, with the stock image hashed
   and in hand, and never against `bootarea`/`cali`/`env`/NVRAM.
3. If rejection → World B; capture the exact error. If accepted → World A; we have our opening.

> Safety gate: this is the first step that could in principle touch the radio's load path. It runs **only** with
> (a) all stock images backed up off-device with SHA-256 (already true, GGL-P1..P3), (b) a tested power-cycle =
> stock restore, (c) no write to `bootarea`/`cali`/`env`/NVRAM, (d) a written rollback printed before each step.
> Prefer to answer the question by *observation of LK variables* before any accept/reject probe.

## Per-system feasibility matrix

| System | PHY on radio | Decode on host | Difficulty | Notes |
|---|---|---|---|---|
| **Analog FM/NTSC-PAL** | ✅ done (patch, World B) | ✅ our `demod/` | **Done-ish** | Already working; keep improving genlock/latency. |
| **HDZero / OpenOFDM** | ⚙ clean-room `dsp_ofdm` exists (replace, World C) | ⚙ `kepyur`/`Auburn` decoders (GPL-2.0) | **Medium** | Builds/installs; **not yet validated on-air**. Fastest second system. License: GPL-2.0 decoders vs AGPL-3.0 platform — check. |
| **Walksnail Avatar** | ❓ no public Sparrow2 PHY | ❓ proprietary codec, encrypted link | **Hard** | Closed protocol; likely needs full clean-room PHY + codec RE. Stretch. |
| **DJI O3/O4 air (non-native pairings)** | partially native | native-ish | **Legal/scope caution** | The radio already speaks DJI digital; "unlocking" here is about pairing/compat, a different problem than analog/HDZero, and closer to DJI's own IP. Flag for owner before any work. |

## Phased research plan (each phase has a decision point)

**Phase O1 — Answer the signature question (read-only → minimal probe).** As above. *Decision:* World A → proceed
to O2 with confidence; World B → pivot to command/patch (A/B) and scope new-protocol work as "blocked pending
signature route" (owner decision, since bypass is allowed under our rule but needs a restore path).

**Phase O2 — Reproduce HDZero/OpenOFDM on our build.** Diff the Open OFDM images' expected firmware (01.00.1600,
their build) against our build 32055; reconcile offsets; attempt a **RAM-only, reboot-reversible** install of the
*existing* clean-room OFDM images on our goggles, on the bench, with a known HDZero VTX. *Decision:* on-air lock
achieved → we have a second system and a validated World-C pipeline → go to O3; no lock → isolate PHY vs host
decode with recorded captures (our `demod/` methodology).

**Phase O3 — Generalize the host decode path.** Factor our `demod/` + `stream/` + VIDEO0 writer so the same host
pipeline accepts analog *or* OFDM *or* a future PHY via a clean interface (sample/packet source → decode →
line-level display). This is pure software, testable offline, and the highest-leverage reusable asset.

**Phase O4 — Scope a third system (owner-gated).** Only after O2 proves World-C end-to-end. Walksnail/DJI-digital
each get their own feasibility spike before any device work, with the legal/IP caution above surfaced to the
owner first.

## What we already have that de-risks this

- **Proven LK-fastboot + RAM-hook path on our exact device** (Phase 1, OpenDJI method) — we are not starting cold.
- **All 12 stock Sparrow2 images in the vault with SHA-256** — restore material exists.
- **A host-side demod/display stack** (`demod/`, `demod/stream/`, VIDEO0 writer) — the reusable half of every
  system.
- **Two independent World-C precedents** (earlynerd, fpvdangy) showing clean-room radio images build and install.

## What we must not do
- No write to `bootarea`/`cali`/`env`/modem NVRAM without an off-device copy **and** a tested restore in the same
  session (AGENTS.md hard rule).
- No shipping/running of prebuilt device binaries (build from source; `SHA256SUMS.txt`).
- No live-device step unless the task explicitly authorizes it; prefer recorded samples and offline tests.
- No DJI-digital "unlock" work before the owner weighs the IP/scope question.

## Immediate next actions (concrete)
1. **O1 read-only — DONE (scaffold):** `tools/recon/lk_fastboot_recon.py` reads LK `fastboot getvar` state
   (secure/unlock/version), read-only by construction, dry-run-validated, guard-tested
   (`tests/test_lk_fastboot_guard.py`). **Needs a tester to run it on-device** once the radio is in LK via the
   OpenDJI bring-up. The accept/reject *write* probe remains a separate, backup-gated tool (not built).
2. Reconcile **build 32055 vs 38460/01.00.1600** offsets for our unit. *(open — see [`README.md`](README.md))*
3. Pull the Open OFDM images' build target + `contract`/`firmware.json` and diff against our Phase-1 addresses.
4. ~~Resolve the queued **Signal Processing** paper~~ **DONE** — it is optical-wireless (VLC) OFDM, not RF FPV;
   not actionable for `demod/`. See [`90-sources.md`](90-sources.md).

Sources: [`90-sources.md`](90-sources.md); [`../FEASIBILITY.md`](../FEASIBILITY.md); [`../ROADMAP.md`](../ROADMAP.md).
