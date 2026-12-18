# agc — automatic receiver gain for range (issue #33)

Spec and code for the automatic receiver-gain controller: the controller (`agc.h`/`agc.c`),
the closed-loop simulator (`sim_agc.py`), the host harness (`test_agc.c`) and the hardware
sweep that measures the real index-to-level map. Gain index 0 is the **lowest** gain and index
13 the **highest** (issue #33: "v0.2 sets the receiver gain to index 0 (the lowest)"), so the
controller raises the index to add gain and lowers it to take gain away.

> **Status: step-down only (hypothesis).** Raising the gain is compiled out (`AGC_RAISE_ENABLED 0`): the
> raise rule cannot tell a clean signal from a weak one, and `rho` alone misses the clipped overload
> measured at 3-5 m. The index-to-level maps and noise model in `sim_agc.py` (which still mirrors the
> raise-enabled controller) are hypotheses, not fitted to measurements. Nothing calls this code yet.

## The problem

v0.1's noise was receiver overload. v0.2 sets the receiver gain to index 0 at start and the
picture is clean — but gain 0 was only tested to 5 m. Far away the signal is weak and a higher
gain is needed, and in flight the distance changes constantly. So the gain must follow the
signal, and it must not hunt.

The gain is written by `release/v0.2/rx_gain.py` (`set N`, N = 0..13). The controller below
never writes anything itself: it only decides **which index** to ask for, and the existing
volatile path (`rx_gain.py set N`, ~210-225 register writes + read-back) does the write. A
power cycle still brings DJI's stock gain back, and the stop path is unchanged.

## Signals the controller uses (all already exist today)

| signal | where it lives | per | what it tells |
|---|---|---|---|
| `rho = \|Σz²\| / Σ\|z\|²` | `demod/dsp/antsel` (integer Q16) | 1 ms chunk, per lane | overload: 0.008-0.024 clean, 0.33-0.90 overloaded (#32 explains why) |
| `q_a`, `q_b` | `stream_ph.h` (`ph_hdr_t`) | 1 ms chunk, per antenna | noise floor; lower is cleaner, `0xffff` = not measured |
| noisy lines / re-locks | the decoder (`cvbs_snap`) | per field | picture quality after the discriminator |

`rho` is the primary overload signal (it is the circularity metric #32 reproduces: a hard-limited
converter fed into the RXDFE quadrature stage collapses, and `rho` rises). `q_a`/`q_b` give the
weak-signal side. The per-field noisy-line count is the slow, picture-level confirmation.

## The unknown: the index-to-level map

The index→r25 register table is known (`rx_gain.py`: `R25 = [0,2,4,6,8,14,15,16,17,18,19,20,22,23]`,
index 12 = stock 22). The index→**carrier level (dB)** map is **not** known and is not linear:
index 9 changed the register but not the carrier level; index 0 dropped it a lot; there are no
measured points between them, and there may be a flat region around r25 18-22. The simulator
therefore tries at least three plausible maps, including one with a flat region, and the
controller is checked to behave on every one of them (or the report says which maps it needs).

## Controller design

The controller is a slow outer loop around the fast antenna selector (`antsel`). It changes the
gain index at most once per second and only when the evidence is consistent, so it never hunts.
It keeps `rho` inside a **target band**: the bottom is the top of the clean range
(`AGC_RHO_CLEAN_Q16` ≈ 0.024), the top is `AGC_RHO_STRONG_Q16` ≈ 0.10. The band top sits well
below the overload threshold (`AGC_RHO_OVERLOAD_Q16` = 0.5, the same value `antsel` and the #32
analysis use), so the carrier never has to reach the overload range for the controller to react.

- **Target band.** Keep `rho` inside [0.024, 0.10]. Below the band the signal is clean but weak
  and the gain can go up; above the band the carrier is getting strong and the gain comes down.
  The per-field noisy-line count (ceiling `AGC_NOISY_CEILING` = 16) is a secondary guard on the
  raise side, so a "weak signal" move never walks into a noisy picture.
- **Step rule.** Move one index at a time. Raise the index (more gain) only when the signal is
  clean but weak: `rho` under the band bottom and the picture still mostly clean. Lower the index
  (less gain) when `rho` is over the band top. The two thresholds are far apart — that is the dead
  band below.
- **Rate limit.** At most one index change per second, and only after a full second of
  consistent (smoothed) evidence. This is the anti-hunt rule: a change is never made on a
  single noisy measurement.
- **Hysteresis.** The "raise gain" threshold (`rho` < 0.024) and the "lower gain" threshold
  (`rho` > 0.10) are separated by a dead band, so a signal sitting anywhere in `rho` ∈ [0.024,
  0.10] is held and does not oscillate between two indices. The steady-state check (fixed
  distance, all three maps) confirms the controller converges on one index and holds it.
- **Overload rule.** When `rho` is over the band top — and a fortiori when it is over the 0.5
  overload threshold — drop the gain one index per dwell; the picture is noise until it does.
  This is the case #32 is about: the converter is hard-limited and the quadrature stage collapses
  the signal. Acting at the band top rather than at the overload threshold is what lets the
  controller track a fast approach *before* it overloads.
- **Weak-signal rule.** A weak (far) signal is clean, so `rho` is low; the controller then raises
  the gain one step per dwell, and the `rho` feedback stops it as soon as the level climbs back
  into the dead band — it never walks a weak signal into overload, because the moment `rho`
  leaves the clean range the raising stops.
- **Write failure.** If `rx_gain.py set N` reports a write failure or a read-back mismatch, the
  controller **holds the current gain** (does not retry in a loop, does not flap) and leaves the
  stop path as it is. The next dwell may try again only if the signal evidence still asks for it.

## Acceptance (from the issue)

- No hunting: at most 1 change per second in steady state, and no flipping between two indices.
- Overload is left within a time the report states and justifies.
- The controller works on every index-to-level map tried, or the report says which maps it needs.
- `python -X utf8 -I security/scan_contribution.py --all` shows 0 BLOCK.

## Fast gain loop (`fastgain.h`, ported from tinkerglass)

> **Status: offline candidate (hypothesis).** Pure, host-tested, called by nothing yet. It needs a per-chunk sample
> peak that our stream does not report today (see "What it needs" below).

`fastgain.h` is the gain loop of [tinkerglass-mod-analog](https://github.com/tinkerglass-org/tinkerglass-mod-analog)
`view/fastgain.h` at commit `8f1d34b` (AGPL-3.0-or-later; credits and their NOTICE in
[`THIRD_PARTY.md`](../../../THIRD_PARTY.md) and [`NOTICE.tinkerglass`](NOTICE.tinkerglass)). It answers the two
reasons the raise side of `agc.c` is compiled out: it reads the **sample peak**, so it sees a clipped overload
directly, and a low peak is a weak signal while a high one is a strong signal, so it can tell "weak" from "clean".

The rule, with tinkerglass's thresholds and times unchanged (samples at 15.36 MS/s, the rate of both projects; peaks
on the 2047 full scale):

| when | what |
|---|---|
| peak ≥ 1536 (−2.5 dBFS) | at once, 3 indices down; 6 when more than 1 component in 4 is there |
| peak ≥ 1408 (−3.3 dBFS) for 2 ms in a row | 1 index down |
| low for 16 ms (longer than a moving quad's fade), then every 2 ms | 1 index up; 2 when peak < 224 |
| a change asked for | nothing else until the caller confirms it (`fastgain_applied`); a failed write puts the index back and holds for 1 s |

What is ours, because our gain axis is not theirs:

- **Index direction.** `rx_gain.py` index 0 is the lowest gain, so "down" is index − k.
- **The up-step guard is learned.** Upstream's hysteresis is a fixed `FG_LOW` = 896, which is 1408 less one 2 dB step
  less 1.9 dB of ripple (with 0.2 dB of margin their gain went to and fro 16 times a second). Our step per index is
  unknown and may be 0 dB (flat region) or 6 dB (index 0 → 1 on the flat map). So "low" means: the peak the next index
  would give, by a per-index estimate, stays under 1408 with 1.9 dB to spare. Each estimate starts at 6 dB and is
  learned from the peaks before and after every single-index change: larger at once, smaller 1/8 at a time. A step
  that turned out bigger than thought cannot be taken again at that level, which is what stops A→B→A hunting.
- **The write is slow and its time unknown.** Upstream writes the radio chips from its hook and sees the change two
  frames later. We write through `rx_gain.py` (~210-225 register writes + read-back over adb, never timed), so a
  change stays pending until confirmed. The harness runs every case at 2, 300 and 1000 ms of write delay.

### Does it hunt? (`test_fastgain.c`)

All three index-to-level maps (linear, flat, step), each at 2 / 300 / 1000 ms write delay, one 1 ms chunk a frame,
booted at DJI's stock index 12 unless stated:

| check | result, all 9 runs |
|---|---|
| steady level, −80 to +20 dBFS in 0.7 dB steps, 10 s after settling | **0 changes** |
| 1.7 dB square ripple at 20 Hz (as upstream), −50 to 0 dBFS in 0.3 dB steps, 10 s after settling | **0 changes** (upstream's bar: ≤ 1) |
| fades 5 ms long, 20 dB deep, 20 a second, for 10 s | **0 changes, 0 ms clipped** |
| noise only | climbs to index 13, no A→B→A |
| every write failing for 10 s | at most one request a second, index stays 12 |
| any change back to the index the change before left, within 1 s (A→B→A), in all the cases above | **0** |

Overload and the flight (the same profile as `sim_agc.py`: 0.3 m → 300 m → 0.3 m in 60 s with a fast low pass; the level
is put at −3 dBFS at index 0 and 0.3 m, falling 20·log10 d, **not fitted to a measurement**):

| case | write 2 ms | write 300 ms | write 1000 ms |
|---|---|---|---|
| switched on close, 17-20 dB over full scale at index 13: clipped | 6-9 ms | 602-903 ms | 2.0-3.0 s |
| the same, limited in the chip at 1650: clipped | 12-15 ms | 1.2-1.5 s | 4.0-5.0 s |
| flight, cold start at index 12: clipped | 6 ms | 602-631 ms | 2.4-4.2 s |
| flight: changes / A→B→A on a signal that moved < 3 dB | 36-50 / **0** | 32-44 / **0** | 26-31 / **0** |

The flight on the step map at 300 ms has two A→B→A in 60 s; in both the level moved by more than 3 dB in between: it
is the fast low pass (16 dB each way in 2 s) being followed, not hunting. For comparison, `agc.c` (one index a second)
needs about 6 s to leave a cold-start overload. With a slow write the clipped time is the write time times the number
of requests (2 to 4): **the speed of this loop is the speed of the write path.**

### What it needs before it can run

1. **A per-chunk peak.** `max(|I|, |Q|)` over the sampled steps the radio core already reads for `antsel`
   (`fastgain_peak_step`, one compare per component). `ph_hdr_t` is exactly 32 bytes and has no free field, so this
   needs a header change or a side channel. Not done here.
2. **A timed write.** The time of `rx_gain.py set N` (or of the 7 live SPI writes alone, without the LUT patch) has to
   be measured; below ~10 ms the loop behaves as upstream's, at 300 ms and more a close-by switch-on clips for that long.
3. **Upstream measurements not repeated by us:** that a signal limited in the chip peaks at 1600 or more (FG_TOP sits
   under it), and that a gain change costs no picture. Both were measured by tinkerglass on 2026-12-12 on their goggles,
   which run firmware 01.00.1600 only. That is the same firmware as the owner's goggles, but our own write path
   (`rx_gain.py`) is verified on 01.00.1400 only, so until we measure them with it they are assumptions.

## Files

| file | what |
|---|---|
| `agc.h` / `agc.c` | the controller: integer-only, no libc, takes `rho`, `q_a`, `q_b`, noisy-line counts; returns the next gain index (or "hold") |
| `sim_agc.py` | the closed-loop simulator: level model (3 index→level maps incl. the flat region), flight profile 0.3 m→300 m→0.3 m in 60 s + a fast low pass, noise model fitted to the issue's table; runs the flight and the steady-state checks and writes `sim_agc_<map>.png` (level / index / noisy lines) |
| `fastgain.h` | the fast, peak-driven gain loop ported from tinkerglass (above): header only, integer only, no libc |
| `test_fastgain.c` | its host harness: the rules frame by frame and the no-hunting checks on every map and write delay; `tests/test_fastgain.py` builds and runs it |
| `NOTICE.tinkerglass` | tinkerglass's NOTICE, unchanged (toolya section 7(b) attribution); it goes with the two files above |
| `test_agc.c` | host harness (`test_agc`): the no-hunt, rate-limit, overload-escape, write-failure and all-map convergence checks against the real `agc.c` |
| `README.md` | this spec + the hardware-sweep list below |

Run the simulator and the harness from a checkout:

```
python -X utf8 demod/dsp/agc/sim_agc.py          # boot index 0 (what v0.2 uses); or: ... sim_agc.py 12
python -m ziglang cc -O2 -I demod/dsp/agc -o test_agc demod/dsp/agc/test_agc.c demod/dsp/agc/agc.c -lm
./test_agc
cc -O2 -std=c99 -Wall -Wextra -o test_fastgain demod/dsp/agc/test_fastgain.c -lm && ./test_fastgain
```

## The smallest hardware sweep to measure the real index-to-level map

We do not know the index→carrier-level map, and the controller is deliberately written to be
robust on every plausible one. To collapse the uncertainty to a single map, run this on the
goggles (drone on R1 5658 MHz, firmware 01.00.1400, same setup as the issue #33 table). Each
point: set the gain with `rx_gain.py set N`, hold the drone at a **fixed** distance, and log for
**60 s** the same fields the issue table already has — per-antenna scan rms and peak, the
per-field noisy-line count, and (if the build has it) `rho` per lane from `antsel`. Fixed
distance is the point: it removes the path-loss variable so the only thing that changes between
points is the gain.

1. **Index 0** at 0.3 m and at 5 m — the two anchors we already have (lowest gain).
2. **Index 12 (stock, r25 22)** at 0.3 m and at 5 m — the other anchor (DJI's default).
3. **Index 6** (r25 14, the middle of the register table) at 5 m — one point between the anchors.
4. **Index 9** (r25 18) at 5 m — the issue saw it change the register but not the level; confirm.
5. **Index 10, 11** (r25 19, 20) at 5 m — fill the suspected flat region around r25 18-22.
6. **Index 3** (r25 6) at 5 m — check whether the low end is linear or stepped.

That is 10 short logs (a few minutes each). What it answers: whether the map is linear, stepped,
or flat around r25 18-22, and where the clean-window top (`AGC_RHO_STRONG_Q16`) should sit on the
real hardware. With those points the simulator's three maps collapse to the measured one and the
controller's two thresholds can be finalised. **Nothing persistent is written** — every point goes
through the same volatile `rx_gain.py set N` path, and at the end DJI's stock value (22) is
restored, exactly as the stop path does today.