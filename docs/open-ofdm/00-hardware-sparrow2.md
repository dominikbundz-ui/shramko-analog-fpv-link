# 00 — Sparrow2 / O4 radio internals and the load path

The Goggles 3 are a **Unisoc (AArch64) host SoC** plus a separate **Sparrow2** radio/modem subsystem. All the
on-device video mods run code on Sparrow2 and render on the host. Understanding Sparrow2's cores and how code
gets onto them is the foundation for unlocking *any* video system.

## Cores and memory (from the analog + OFDM source reads)

| Block | What it is | Role in the mods |
|---|---|---|
| **AP** | Cortex-M7 application core | Runs the main receive hook (`radio_hook.bin` / `ap_ofdm`). Tuning, bandwidth, gain, host command handling. |
| **CP** | Cortex-M7, ~**624 MHz**, normally idle | The spare core the mods offload onto. Analog: antenna combining (`cp_hook`, loaded into CP ITCM at `0x0006e500`, ~6912 B, via a one-word branch patch at `0x00004118` in CP FreeRTOS Idle). OFDM: `cp_ofdm` / L1C. |
| **DSP** | CEVA-XC vector DSP | OFDM branch replaces it with `dsp_boot.bin` / `dsp_rpc.bin` for OFDM demod. |
| **L1C** | Lower-MAC/PHY core + ITCM | Band table lives here (widened to 5470–5970 MHz). Analog legacy path patches an RX-only wideband path in L1C ITCM; OFDM `--l1c-lite` replaces it. |
| **A55 host** | Unisoc application CPU (Linux/Android) | Runs the user-facing process `dji_glasses`, the `analog_view` demod/overlay, framing, OSD, display. The mod loader is **LD_PRELOAD**ed into `dji_glasses`. |

Key memory facts from the source:
- **SHARERAM receive ring** at base `1932460032` (`0x73320000`), with an MPU region; the hook caches a 2 MiB
  window at `0x73200000` for it.
- **MPU regions** are reprogrammed per mod (regions 10–14 seen): mapping `0x73000000–0x733fffff`, a non-cacheable
  region for the N3 "seize" flag, write-back regions for the CP output buffer at `0x61180000`, etc.
- **Hook load address** `hook_at = 0x51000` (331776), `hook_max = 24576`, `hook_min = 1024` (analog `contract.json`).
- **Gain** via SPI/RF-serial writes to the receiver chips; **four receiver chains** (mask 15, count 4), combined
  on the CP core by default.

## The load path (how code reaches Sparrow2) — the crux

This is the mechanism every own-radio mod depends on. Synthesized from our `FEASIBILITY.md` (OpenDJI method) and
the `view/load.c` source read of `tinkerglass-mod-analog`:

1. **Reboot Sparrow2 into BootROM → Little Kernel (LK) fastboot.** Done via `die_probe` / reset+power pins;
   the LK console is driven over USB at 921600 baud (`dw`/`mw`/`mb`/`mc` memory commands, plus `fastboot`).
2. **Stage DJI's stock stage images and let the die decrypt them in RAM.** The 12 stock Sparrow2 images are
   staged; the **die's hardware keys decrypt them into RAM**. This is why the project's earlier dead end
   (needing the secure-world key to read `cp.img`) is **not** on the critical path for a RAM approach — you let
   DJI's own boot chain do the decryption, then act on the plaintext in RAM.
3. **Then one of two things:**
   - **(a) Patch the decrypted stock image in RAM.** Analog writes a small hook into free AP ITCM (`mw`, not
     `flash:`) and points the start slot at it; the legacy L1C path "dynamically unlocks the strictly RX-only
     wideband path in L1C ITCM … signature-verified with rc_cal bounds checks and restored to stock on exit."
   - **(b) Replace AP/CP/DSP wholesale with clean-room images in RAM.** The Open OFDM branch loads
     `ap_ofdm.bin`, `cp_ofdm.bin`, `dsp_boot.bin`, `dsp_rpc.bin` (its own sources) so that "nothing of DJI's
     firmware runs on the radio chip then."
4. **`view/load.c` also runs `fastboot flash:` on the *stock* stage images** (`modem-sparrow-*`, `dsp.img`,
   `l1c.img`, `cp.img`, `ap.img`) as part of bringing the radio up, and widens the band table. The mod's comment
   says the hook itself "goes to the radio's RAM."
5. **Everything is volatile.** `cp_hook` comment: *"100% volatile RAM; leaving analog reloads stock firmware."*
   Power-cycle = 100% stock. No flash write for the mod payload.

### The "encrypted CP firmware boundary" (Rosiv's wall) — and why the mods pass it

`Rosiv-analog-rx` is **"blocked at the firmware boundary"**: the capture/tune capability *"lives inside the
Sparrow2 CP firmware, which is encrypted and not dumpable at this access level."* Its unit is
`mp_state=production, secure_debug=0`, so the factory RF shortcut is closed; the stock `sdr_shell` is silent;
userspace has no raw-sample API.

The working mods do **not** need to read that encrypted logic:
- **Analog / legacy L1C path:** patches the stock image *after* the die has decrypted it in RAM — it reads/writes
  plaintext RAM, never the encrypted on-flash image.
- **Open OFDM:** doesn't read DJI's CP at all — it **supplies its own** CP/AP/DSP code.

**[inference — the pivotal open question]** For the replacement approach to work, the LK fastboot path must
accept images that are *not* DJI's signed stock. Two possibilities, and we don't yet know which is true:
- **(A)** LK does **not** enforce a signature at this stage/access level → any custom radio firmware loads →
  unlocking arbitrary HD systems is "only" a software/decoder problem.
- **(B)** LK **does** enforce a signature, and the OFDM images are accepted via some additional step the public
  pages don't describe (the reports explicitly say *"no page says how the radio accepts a custom CP or AP
  image"*).

Resolving A-vs-B is **research action #1** (see [`60-unlock-hd-research-plan.md`](60-unlock-hd-research-plan.md)).
Note our own `FEASIBILITY.md` Route B wording — the wall is *"private knowledge of the command contract, not the
signature check itself"* — which leans toward (A) for the *patch* path, but the *replace* path is the one that
matters for other HD systems.

Sources: [`90-sources.md`](90-sources.md) and our own [`../FEASIBILITY.md`](../FEASIBILITY.md).
