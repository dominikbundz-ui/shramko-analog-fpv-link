# mrc4 — four antennas combined into one phase stream (maximal ratio combining)

Issue #34 (combining antennas in the live stream). A port of `view/mrc4.c` and its test from
[tinkerglass-org/tinkerglass-mod-analog](https://github.com/tinkerglass-org/tinkerglass-mod-analog) at commit
`8f1d34b22454f5da540c87a46fb7d7d121500d7b` (AGPL-3.0-or-later; see [NOTICE.tinkerglass](NOTICE.tinkerglass) and
[THIRD_PARTY.md](../../../THIRD_PARTY.md)). **Host-tested kernel only: nothing here is wired into the stream or the
goggles yet.**

## What it does

Input: frames of `IQP_FMT_IQ8X4` samples, `[I0 Q0 I1 Q1 I2 Q2 I3 Q3]` as int8 per sample (tinkerglass: the format the
radio's dump engine writes when three or four antennas are in its mask). Output: one phase byte per sample (1/256
turn, the `IQP_FMT_PHASE8` contract, discriminator = byte subtraction), or the combined I/Q (`mrc4_iq`) for a filter
before the phase is taken.

Per frame (`weights()` in [mrc4.c](mrc4.c)):

1. From every 16th sample, each antenna's power `p_k` and its correlation `c_k = Σ x_k · conj(x_r)` with the
   reference antenna `r`, IIR-smoothed over frames (`SUM_K = 0.25`).
2. The reference is the strongest antenna; it changes only when another has `REF_UP = 2×` its power (each change turns
   the output phase once).
3. Weights `w_k = conj(c_k) / sqrt(p_r)`: rotates each antenna onto the reference and weighs it by its amplitude
   (equal receiver noise assumed). Quantised to int8 with `Σ|w| ≤ 254`, so `y = Σ w_k x_k` fits int16 without
   saturation; the samples' DC bias (the dump's `>> 4` rounds down) is removed through the sum's start value.
4. `y`'s phase from the 7+6-bit table in [iqp_phase.h](iqp_phase.h) (OpenDJI, MIT), after a shift that brings
   `|I|, |Q|` under 64. On aarch64 the combine runs in NEON (8 samples an instruction); elsewhere a scalar loop that
   gives the same bytes.

FPV reading: with four equal, independent-noise antennas the ideal MRC gain is 10·log10(4) = 6.02 dB of carrier to
noise, which for FM above threshold is the same in baseband SNR, and it pushes the FM threshold (where sparklies
start) down by the same amount. Two equal antennas give 3.01 dB. The weighting keeps a weak antenna from adding its
noise at full weight, so one good antenna plus three bad ones is no worse than the good one alone.

Not freestanding: it uses `float`, `sqrtf` and `lrintf` once per frame. It is for the A55 (Linux) side, not the
Cortex-M7 hook; `antsel` stays the M7-side, integer-only selector.

## How it relates to what we have

| | `antsel` ([../antsel](../antsel/README.md)) | `fmk_mrc_block` (`fm_mrc_lut.h`) | `mrc4` (this) |
|---|---|---|---|
| Antennas | 2 lanes | 2 lanes | 4 |
| Domain | selection, or flags MRC | product domain (post-detection): `a1·conj(a0) + b1·conj(b0)` | pre-detection: complex sum of the I/Q, then one phase |
| Input | 16-bit I/Q stats per chunk | 16-bit I/Q | 8-bit I/Q, `IQ8X4` |

Pre-detection combining failed on our two-lane pair captures (`t_a0c`, `b5_0c`): one lane's phase is never locked to
the other's, so the plain complex sum fades (docs/latency/ECOSYSTEM-DEEPDIVE-1211.md, M3: 7-9 clicks/1000 against 0
for the product-domain MRC). `mrc4` is not a plain sum: a branch is weighed by its frame correlation with the
reference, which a wandering phase drives towards zero. [test_mrc4_phase_noise.c](test_mrc4_phase_noise.c) checks that
on synthetic Wiener phase noise. It does **not** model the other faults of our lanes (quadrature imbalance / improper
lanes, DMA stalls), so the M3 verdict is not reopened by this PR: that needs a four-antenna capture.

## Tests

```sh
# from the repository root
python -X utf8 -I -m pytest -q tests/test_mrc4.py
# or by hand
cc -O2 -std=gnu11 -I demod/dsp/mrc4 -o test_mrc4 demod/dsp/mrc4/test_mrc4.c demod/dsp/mrc4/mrc4.c -lm && ./test_mrc4
```

Results on this port (x86-64 gcc 13, scalar path; the aarch64 `-O3` NEON build under qemu-aarch64 prints the same
checksum). Synthetic FM: 3 MHz peak deviation at 15.36 MS/s, per-antenna rotation, DC and Gaussian noise, 16-bit
samples `>> 4` to int8. "one" is a single antenna's 16-bit phase byte (the PHASE8 path); SNR is of the 3-sample
averaged phase step.

| Antennas | CNR dB | one | four | gain | pass if gain ≥ |
|---|---|---|---|---|---|
| 4 equal | 10 | 6.9 | 12.8 | +5.9 | +5.0 |
| 4 equal | 14 | 11.0 | 16.8 | +5.9 | +5.0 |
| 4 equal | 18 | 14.9 | 20.7 | +5.8 | +5.0 |
| 4 equal | 24 | 20.4 | 26.1 | +5.6 | +4.0 |
| 2 equal, 2 off | 14 | 11.0 | 13.9 | +2.9 | +2.5 |
| 0 / −3 / −6 / −10 dB | 14 | 11.0 | 13.6 | +2.6 | +2.0 |
| 1, 3 at −20 dB | 12 | 8.9 | 9.0 | +0.1 | −0.5 |
| 1, 3 off | 12 | 8.9 | 8.9 | −0.0 | −0.5 |

Checksum of every combined phase byte: `41dfa0ba`, identical to the upstream `view/mrc4.c` built from the pinned
commit, so the port is bit-exact. The gain falls slightly at high CNR because the 8-bit input is ~16× coarser than the
16-bit single-antenna reference.

Our phase-noise check (one clean antenna, the others with Wiener phase noise σ per sample, CNR 14 dB):

| Antennas | gain | pass if ≥ |
|---|---|---|
| 1 + 3 wandering, σ 0.3 rad (decorrelated in ~11 samples) | −0.1 | −0.5 |
| 1 + 3 wandering, σ 0.05 rad (~400 samples) | +0.7 | −0.5 |
| 1 + 3 wandering, σ 0.005 rad (~40 000 samples) | +5.6 | −0.5 |
| 2 + 2 wandering, σ 0.05 rad | +3.2 | +2.0 |

## Open, and unverified claims

- **Four receive chains on Goggles 3, and the `IQ8X4` format, are tinkerglass's claims, not ours.** Their README says
  the radio has four receivers (six antennas, two behind switches) and that the dump engine writes 8-bit I/Q of all
  four for a mask of three or four antennas; measured on firmware 01.00.1600. DJI's spec page
  (<https://www.dji.com/goggles-3/specs>) does not state the antenna or receiver count. Our hook and all our captures
  are two-lane and on firmware 01.00.1400. **Unverified here.** The owner's Goggles 3 run 01.00.1600 (2026-12-18), the
  firmware tinkerglass measured on, so a four-antenna capture on that unit is the way to check both claims.
- **Cost.** Tinkerglass's comment in `mrc4.c` says an earlier version with 16-bit weights and a 32-bit sum took 18 ns a
  sample on the goggles (2026-12-10), and that the 8-bit weights used now let the NEON multiply-accumulates take 8
  samples an instruction; they give no number for the current version and we have measured neither. At 15.36 MS/s the budget is 65 ns a sample on one
  A55 core.
- **The weights come from the frame they are applied to** (block-adaptive). That is fine on a buffered frame but adds
  one frame of latency (4094 samples ≈ 0.27 ms at 15.36 MS/s in the test) if frames are not already buffered.
- **Patent note.** US9813659B1 (see [THIRD_PARTY.md](../../../THIRD_PARTY.md)) claims signal-strength-weighted mixing of
  synchronised receivers; amplitude-weighted MRC is that kind of mixing. The legal check before any release, already
  open for the two-lane MRC, covers this too. Not legal advice.

## Files

| File | What | Licence |
|---|---|---|
| [mrc4.h](mrc4.h), [mrc4.c](mrc4.c) | the kernel (upstream `view/mrc4.{h,c}`, only the include changed) | AGPL-3.0-or-later |
| [iqp_phase.h](iqp_phase.h) | phase table and shift picker (subset of upstream `view/iq_pack.h`, from OpenDJI) | MIT |
| [test_mrc4.c](test_mrc4.c) | upstream `test/mrc4_test.c`, only the includes changed | AGPL-3.0-or-later |
| [test_mrc4_phase_noise.c](test_mrc4_phase_noise.c) | ours: wandering-phase branches | AGPL-3.0-or-later |
| [NOTICE.tinkerglass](NOTICE.tinkerglass) | tinkerglass NOTICE, verbatim (toolya section 7(b) terms) | — |
| [LICENSE.OpenDJI](LICENSE.OpenDJI) | OpenDJI MIT licence, verbatim, for iqp_phase.h | — |
| [../../../tests/test_mrc4.py](../../../tests/test_mrc4.py) | pytest wrapper: builds and runs both, checks the checksum, NEON under qemu if present | AGPL-3.0-or-later |
