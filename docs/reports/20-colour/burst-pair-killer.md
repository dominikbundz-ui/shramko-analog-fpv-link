# Colour killer: AnalG3N's PLL coherence vs tinkerglass's burst agreement across lines

Question (2026-12-18): the live colour decoder of PR #2 (`colour-live`, candidate `c1`) takes its NTSC colour stage
from AnalG3N v9.1. tinkerglass-mod-analog decodes colour differently: "A weak burst can still carry reliable colour:
the decoder checks whether its phase agrees across lines" ([README][tg-readme]). Which approach is better for our
decoder, and on our recordings?

Everything here is offline: synthetic NTSC and the recordings `demod/data/s8_1.iq` and `s8_6.iq`, on a PC. No device
was run or written.

## The two approaches

Both measure one burst phasor per line, `A = 2 * mean((v - blank) * e^{-j w n})`, in a frame where the subcarrier runs
freely from sample to sample. NTSC has 227.5 subcarrier cycles a line, so in that frame a real burst keeps its phase
from line to line, and noise does not. Both put the burst on −U and use its amplitude for ACC.

| | AnalG3N (c1, `CVS_BURST_PAIR=0`, the default) | tinkerglass (`view/fm_cvbs_demod.c` @ [`8f1d34b`][tg-src]) |
|---|---|---|
| Phase reference | IIR phasor PLL, `pll = 0.78 * pll + 0.22 * A` (about 5 lines), with crystal-drift tracking (`fsc_dphi`) | the mean of this line's and the last line's burst, `M = A + A'` |
| Killer | hysteresis on `|pll|` (on > 0.022, off < 0.015) and `|pll| / mean|A|` (on > 0.46, off < 0.34); per-line amplitude gate 0.022 .. 0.65 | the two lines must agree, `|A + A'|^2 / 2(|A|^2 + |A'|^2) >= 0.8`, and `|A|` be 0.2x .. 2x nominal (0.2 of the blanking-to-white span), for 3 lines in a row (votes +1 / −2, max 8) |
| Saturation | soft ramp `c_sat = (|pll| − 0.015) / 0.024`, ACC `0.15 / |pll|` | full chroma once accepted, ACC `2 * nominal / EMA(|A|)` (EMA 1/8) |

The `|pll| / mean|A|` coherence of AnalG3N is the right idea, but an IIR over about 5 lines of noise alone keeps a
fair part of its input's magnitude, so it crosses the 0.46 threshold often (the false-colour rows below), and the
amplitude gates (0.022 of the span) are below what wide-band noise puts into the burst window.
tinkerglass asks for agreement of two independent measurements with a threshold (0.8) that two unrelated phasors
reach only rarely (expected 0.5), and then for 3 such lines in a row.

## What was built

`colour-live/source/daemon_c1/stream/cvbs_stream.c` gets a compile-time switch `CVS_BURST_PAIR` (default 0, the
default build is unchanged: the x86-64 `gcc -O2` code of `cvbs_stream.c` disassembles identically before and after,
also with `-DCVS_AAMP=1` and `-DCVS_D2_COLOUR=1`):

- `1`: tinkerglass's killer (pair agreement, plausibility, votes) decides which lines get colour; the phase reference,
  the soft ramp and ACC stay c1's PLL. This is the merge.
- `2`: as 1, plus tinkerglass's reference (two-line mean) and its ACC (EMA of the accepted bursts), no soft ramp.

`colour-live/tools/colour_bench/burst_ab.c` drives the real decoder with either input and prints the share of colour
rows, the hue error of 75 % bars (mean, and RMS over single rows) or, on a recording, the row-to-row jitter of the
burst reference. `tests/test_burst_pair.py` builds modes 0 and 1 and pins the numbers below.

## Results

Synthetic: 525-line interlaced NTSC, 75 % bars at `--chroma 0.5`, VTX subcarrier +20 ppm, 8 frames (the first 2 are
acquisition). `burst` is relative to the standard 40 IRE p-p burst (1 = 20 IRE peak; 0.4 reads 0.075 of the span in
the decoder, 0.4 x 0.2 less the window's edges). `noise` is white Gaussian noise, RMS in int8 FM phase codes
(127 codes = π rad; the sync tip is 40 codes deep). That is a stress test, not a calibrated C/N: a real FM
discriminator's noise rises with frequency, so it hits the subcarrier harder than the low video frequencies.

| burst | noise | colour rows, mode 0 / 1 / 2 | hue error max of bar means, deg (0 / 1 / 2) | per-row hue RMS, deg (0 / 1 / 2) |
|---|---|---|---|---|
| 1 | 0 | 1.000 / 1.000 / 1.000 | 0.24 / 0.24 / 1.17 | 0.39 / 0.39 / 1.08 |
| 0.4 | 6 | 1.000 / 0.997 / 0.997 | 0.40 / 0.40 / 1.44 | 7.1 / 7.1 / 9.2 |
| 0.4 | 10 | 1.000 / 0.959 / 0.959 | 1.01 / 0.92 / 1.62 | 12.0 / 11.9 / 15.3 |
| 0.4 | 14 | 1.000 / 0.750 / 0.750 | 0.89 / 0.92 / 1.35 | 16.7 / 16.6 / 20.8 |
| 0.25 | 8 | 1.000 / 0.450 / 0.450 | 2.06 / 2.16 / 2.28 | 14.2 / 13.3 / 16.6 |
| 0.15 | 6 | 0.995 / 0.014 / 0.014 | 0.33 / 2.25 / 4.29 | 16.7 / 15.8 / 16.0 |
| **0 (no burst, no colour)** | 12 | **0.439** / 0.001 / 0.001 | false colour | |
| **0 (no burst, no colour)** | 20 | **0.785** / 0.006 / 0.006 | false colour | |
| 0 (no burst, bars) | 8 | 0.036 / 0.000 / 0.000 | 35 / – / – | |

Seeds 2 and 3 give the same picture (no burst, noise 12: mode 0 0.41 / 0.39, mode 1 0.000 / 0.001; burst 0.25,
noise 8: mode 0 1.00 / 1.00, mode 1 0.53 / 0.51).

Recordings, 20 passes end to end (the first is acquisition), as `colour_replay.sh` loops them:

| file | burst measured (median, of nominal) | pair agreement (median / 10th percentile) | colour rows, mode 0 / 1 / 2 | reference jitter row to row, deg RMS (0 / 1 / 2) |
|---|---|---|---|---|
| `s8_1` | 0.168 of span (0.84x) | 0.999 / 0.998 | 0.984 / 0.934 / 0.934 | 3.17 / 3.01 / 2.99 |
| `s8_6` | 0.156 of span (0.78x) | 1.000 / 0.997 | 0.980 / 0.940 / 0.940 | 3.44 / 3.47 / 3.15 |

On both recordings every row that mode 1 leaves grey lies at the replay loop seam (rows 152 .. 168, where the 10.9 ms
file ends and starts again with a jump in line and subcarrier phase) or in one short dropout (rows 62 .. 65) that
mode 0 also drops in part: mode 1 needs 3 agreeing lines to come back after a break, mode 0 coasts its PLL. In
continuous video the two are the same on these files. The bursts there are strong (0.8x nominal) and agree from
line to line almost perfectly, so they do not tell the killers apart; the synthetic sweeps do.

## Verdict

(18 Dec, against tinkerglass `8f1d34b`; see the update of 24 Dec below, which recommends mode 3.)

- **Use tinkerglass's killer with c1's PLL reference: `CVS_BURST_PAIR=1`.** It removes the false colour that
  AnalG3N's killer puts on noise (44 % and 79 % of the rows with no burst at all, the "rainbow confetti" on a fading or
  B&W signal), keeps the hue and the per-row hue noise of c1 wherever it shows colour, and loses nothing on our
  recordings except about 4 rows after a break.
- **Not mode 2.** tinkerglass's two-line reference is noisier than c1's 5-line PLL (per-row hue RMS +2 .. +4 deg) and
  lags a crystal offset by half a line (about 1 deg at +20 ppm: 0.5 x 227.5 x 20e-6 x 360 deg = 0.8 deg); its ACC
  lets saturation drop under noise (94.5 vs 105 codes at burst 0.4, noise 14).
- **The price:** below about 0.3x nominal burst with noise, mode 1 shows less colour (0.25x, noise 8: 45 % of the
  rows; 0.15x: none, below tinkerglass's 0.2x plausibility floor), where c1 kept colour with the right hue. That is
  the trade tinkerglass made on purpose: grey instead of wrong colour.
- The default build stays mode 0, as every other decoder bit of PR #2; switching the default is the owner's call after
  a flight A/B on the goggles (`colour-live/tools/live_ab_bench.sh`).

Measured but not shipped: comparing each burst with the PLL's prediction instead of with the last line (5 lines of
integration instead of 1) brings mode 1 to 0.64 colour rows at 0.25x / noise 8 and 0.91 at 0.4x / noise 14, with
the same false colour on noise (0.001 / 0.006). Worth a follow-up; the 0.2x floor would still apply.

## Update 2026-12-24: tinkerglass v0.9.0 (`bae86d2`)

The comparison above is against tinkerglass at `8f1d34b` (v0.6.0). Since then (147 commits to `76e1005` on 21 Dec, 10
more to `bae86d2` / v0.9.0 on 24 Dec, none of the last 10 in `view/fm_cvbs_demod.c`) their NTSC killer has a second
path, from `cb0e9f0` "analog: calmer picture on a weak signal" (MacieGx), part of `weak_picture` ([README][tg-readme-new],
"A weak picture gets less bandwidth"; [source][tg-src-new], `decode_scanline`, NTSC branch after the vote):

- The per-line vote above is unchanged (same constants, same `accept`).
- New: the burst phasor is smoothed over lines (EMA 1/8), turned once per elapsed line by the mean line-to-line turn
  (EMA 1/256 of `A * conj(A')`; up to 64 lines of gap, then it starts again), its mean `|A|` kept alongside. `kb_on`
  turns on when the smoothed burst is plausible (0.2x .. 2x nominal) and its coherence `|kb| / mean|A|` > 0.6, off
  below 0.4. The line is colour if the vote **or** `kb_on` says so. The phase reference stays the line's own (theirs) /
  the PLL's (ours).
- In tinkerglass this OR applies only while `weak_picture` is engaged (`d->wk`: the field's median sync-tip noise at
  or above `WEAK_ON` = 14, about CNR 16 by their comment; off again below 3/4 of that). On a strong picture their killer
  is still exactly the `8f1d34b` one, so the A/B above still holds for strong signals.
- Their reason: "at a weak signal the per-line vote leaves grey bands (colour on 43 % of the lines at CNR 2)". That is
  the price we measured for mode 1.

Our decoder has no per-field sync-tip noise median, so `CVS_BURST_PAIR=3` is mode 1 with the smoothed-burst switch
**always** on (tinkerglass's weak-signal behaviour at any noise). Phase reference, soft ramp and ACC stay c1's PLL. The
default build and modes 1 and 2 are unchanged (x86-64 `gcc -O2` disassembly of `cvbs_stream.c` identical before and
after for modes 0, 1, 2).

Same runs as above (mode 2 omitted, unchanged):

| burst | noise | colour rows, mode 0 / 1 / 3 | hue error max of bar means, deg (0 / 1 / 3) | per-row hue RMS, deg (0 / 1 / 3) |
|---|---|---|---|---|
| 1 | 0 | 1.000 / 1.000 / 1.000 | 0.24 / 0.24 / 0.24 | 0.39 / 0.39 / 0.39 |
| 0.4 | 6 | 1.000 / 0.997 / 1.000 | 0.40 / 0.40 / 0.40 | 7.1 / 7.1 / 7.1 |
| 0.4 | 10 | 1.000 / 0.959 / 1.000 | 1.01 / 0.92 / 1.01 | 12.0 / 11.9 / 12.0 |
| 0.4 | 14 | 1.000 / 0.750 / **1.000** | 0.89 / 0.92 / 0.89 | 16.7 / 16.6 / 16.7 |
| 0.3 | 8 | 1.000 / 0.823 / **1.000** | 1.83 / 1.61 / 1.83 | 12.0 / 11.8 / 12.0 |
| 0.25 | 8 | 1.000 / 0.450 / **0.954** | 2.06 / 2.16 / 1.98 | 14.2 / 13.3 / 13.8 |
| 0.15 | 6 | 0.995 / 0.014 / 0.015 | 0.33 / 2.25 / 2.30 | 16.7 / 15.8 / 15.5 |
| **0 (no burst, no colour)** | 12 | **0.439** / 0.001 / 0.001 | false colour | |
| **0 (no burst, no colour)** | 20 | **0.785** / 0.006 / 0.010 | false colour | |
| 0 (no burst, bars) | 8 | 0.036 / 0.000 / 0.000 | | |

Seeds 2 and 3: no burst, noise 12: mode 3 0.000 / 0.001; noise 20: 0.010 / 0.011; burst 0.25, noise 8: 0.966 / 0.968
(mode 1 0.534 / 0.507).

Recordings, 20 passes: `s8_1` mode 3 0.980 colour rows, reference jitter 3.18 deg (mode 0 0.984 / 3.17); `s8_6` 0.980,
3.44 deg (mode 0 0.980 / 3.44). The rows mode 1 lost at the loop seams and in the short dropout come back, because the
smoothed burst coasts over a gap of up to 64 lines as mode 0's PLL does.

What changes in the verdict:

- **Recommended now: `CVS_BURST_PAIR=3`.** It keeps mode 1's gain (false colour on pure noise 0.1-1 % of the rows
  instead of mode 0's 44-79 %) and removes most of mode 1's price: colour on 95-100 % of the rows down to 0.25x nominal
  burst with noise (mode 1: 45-82 %), with mode 0's hue and per-row hue noise. Below 0.2x nominal (0.15x) it stays grey,
  as tinkerglass, by design.
- **Different from tinkerglass on strong signals:** theirs uses the smoothed switch only while `weak_picture` is on;
  ours always. On our strong recordings that only shows as colour kept across the replay seams (mode 0 does the same).
  Not measured: how many lines of colour stay on after a burst stops for good (camera switched to B&W, another VTX).
  Estimate from the EMA: a 0.84x burst falls under the 0.2x floor after about 11 lines (0.875^n < 0.24), about 0.7 ms,
  versus 1-2 lines for mode 1's vote. A noise-gated variant (tinkerglass's `WEAK_ON` on a sync-tip noise median) would
  need that estimator in our decoder first; it is not ported here.
- Not ported in this PR (it is not the killer): the rest of `weak_picture` (narrower luma comb filter, chroma smoothing
  across and down the lines, coring). That is decoder work for PR #2 or a follow-up.
- The default build still stays mode 0 until a flight A/B on the goggles; no device was run for this update either.

## Reproduce

```bash
D=colour-live/source/daemon_c1/stream
for m in 0 1 2 3; do gcc -O2 -std=gnu11 -D_GNU_SOURCE -I$D -Idocs/latency/prior-art/kernel -DCVS_BURST_PAIR=$m \
    -o burst_ab_$m colour-live/tools/colour_bench/burst_ab.c $D/cvbs_stream.c -lm; done
./burst_ab_1 --frames 8 --burst 0 --chroma 0 --noise 12          # false-colour test
./burst_ab_1 --frames 8 --burst 0.25 --noise 8                   # weak burst
./burst_ab_1 --iq demod/data/s8_1.iq --loop 20                   # recording
./burst_ab_3 --frames 8 --burst 0.25 --noise 8                   # weak burst, smoothed switch
python -X utf8 -I -m pytest -q tests/test_burst_pair.py
```

The modes 1, 2 and 3 also build for aarch64 with NEON (`clang --target=aarch64-linux-gnu -ffreestanding -O2
-DCVS_NEON=1`, no warnings with `-Wall`); the daemon's own build (`rebuild.sh`, zig) and an on-goggles run were not
done here.

## Source and licence

The killer of modes 1 and 2 is re-implemented from tinkerglass-mod-analog `view/fm_cvbs_demod.c` at commit
`8f1d34b22454f5da540c87a46fb7d7d121500d7b` (lines 70-75 and 1265-1372: constants, pair agreement, votes, two-line
reference, ACC EMA). That file is marked `SPDX-License-Identifier: MIT`, `Copyright (c) 2026 LAP87 and contributors
(https://github.com/LAP87/OpenDJI, sdr/)`; its MIT text is tinkerglass's `view/LICENSE.OpenDJI`, the same licence and
holder as `colour-live/LICENSES/OpenDJI-MIT.txt`. No tinkerglass file is copied. tinkerglass's `NOTICE` (toolya's
section 7(b) attribution term) covers works based on toolya; our reading is that these few lines from an MIT file are
not, but we credit tinkerglass in `colour-live/NOTICE.md` and `THIRD_PARTY.md` all the same. Not legal advice.

[tg-readme]: https://github.com/tinkerglass-org/tinkerglass-mod-analog/blob/8f1d34b22454f5da540c87a46fb7d7d121500d7b/README.md
[tg-src]: https://github.com/tinkerglass-org/tinkerglass-mod-analog/blob/8f1d34b22454f5da540c87a46fb7d7d121500d7b/view/fm_cvbs_demod.c
[tg-src-new]: https://github.com/tinkerglass-org/tinkerglass-mod-analog/blob/bae86d2436886f311a7defcb132ba024c169c86f/view/fm_cvbs_demod.c
[tg-readme-new]: https://github.com/tinkerglass-org/tinkerglass-mod-analog/blob/bae86d2436886f311a7defcb132ba024c169c86f/README.md
