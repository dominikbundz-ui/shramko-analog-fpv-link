# FM click filter, channel filter and steady black on our recordings

Date: 2026-12-18. Offline only: nothing here has run on the goggles.

## What was ported

Three optional filters from [tinkerglass-mod-analog](https://github.com/tinkerglass-org/tinkerglass-mod-analog) at commit
`8f1d34b` (Copyright (c) 2026 Zuim, AGPL-3.0-or-later; its NOTICE is kept in
[`demod/cvbs_snap/NOTICE.tinkerglass`](../../../demod/cvbs_snap/NOTICE.tinkerglass)). Their measurements are in
their `FM-CLICKS.md`; the code is `view/fm_cvbs_demod.c` (`phase8_impulses`, the `steady_black` branch) and
`view/iqlp.c`. We rewrote the integer and NEON code in float for our snapshot decoder
[`cvbs_snap.c`](../../../demod/cvbs_snap/cvbs_snap.c) and for its numpy twin [`fm_ntsc.py`](../../../demod/fm_ntsc.py).

| `opts` bit | Name | What it does here |
|---|---|---|
| 1 | phase impulses | Two discriminator steps of opposite sign, both at least 24/256 of a turn (0.589 rad): the phase sample between them goes midway between its neighbours. Runs before our click clamp (`|dφ| > 2.6` rad → hold). |
| 2 | channel filter | Their 7 Q15 taps `25541 | 5712, -2756, 657` on I and Q of each antenna before the discriminator, centred instead of 3 samples late. On I/Q at 15.36 MS/s: 0.993 at 3 MHz, 0.97 at 3.6, 0.91 at 4.2, 0.50 at 6 MHz. Only at 15.36 MS/s; the decoder runs without it at any other rate. |
| 4 | steady black | Each line's black level from a porch tracker in line order (mean of the first 16 lines, then 1/8 of each error, the error capped at 15 % of the sync height) instead of our ±4-line median. |

All three are **off by default** (`cvbs_snap_init` sets `opts = 0`), so the decoder and every number in
[`demod/data/README.md`](../../../demod/data/README.md) are unchanged. `decode_data` takes `OPTS=n` and `fm_ntsc.py`
takes `--opts n`.

Two details of their code that we did not take over as stated:

- Their comment calls the taps "a Hamming-windowed sinc at 6 MHz". A 7-tap Hamming sinc at 6 MHz has other taps
  (`243, -1569, 5043, 25336, …`); the nearest Hamming sinc to theirs is at 5.78 MHz and is still up to 0.035 off.
  We use their taps as published, because those are what they measured.
- Their filters sit behind a four-antenna pre-detection combiner and 8-bit phase bytes. Ours sit behind our
  post-detection MRC (each antenna filtered on its own) or a single antenna, in float.

## How it was measured

[`click_gain.py`](click_gain.py) repeats their "made weak by added noise" test on our three good recordings
(`s8_1`, `s8_6` single antenna; `t_a0c` with MRC of both antennas; all 15.36 MS/s, NTSC, R1 5658 MHz). Complex
Gaussian noise is added at a carrier-to-noise ratio (CNR) from 2 to 16 dB in 0.5 dB steps, 6 seeds, the same noise
for every setting. Each noisy decode is compared with the **same setting's** clean decode, on the rows both
wrote. A row is *good* when its RMS error is under 5 IRE; a row the line gate drops counts as not good, so a filter
cannot win by dropping lines. The gain is how much more noise a setting takes before half (0.5) or 90 % (0.9) of
the clean rows are still good.

The noise shape matters, because our captures already pass a sharp receive filter: the spectrum of `s8_1` is
flat to about 5.1 MHz and below −60 dB from 5.4 MHz (−80 dB at 5.5 MHz); `s4_3` and `t_a0c` show the same edge.
`--noise band` (the realistic case) cuts the added noise there; `--noise white` fills the whole ±7.68 MHz,
which stands for a receiver with a wider channel than our captures have.

## Results

Gain against the old decoder, dB, at good = 0.5 | 0.9 (positive = the picture survives more noise). `t_a0c` with
MRC never reaches 0.9 in this sweep, so only the 0.5 point is given.

| Setting | `s8_1` band | `s8_6` band | `t_a0c` MRC band | `s8_1` white | `s8_6` white | `t_a0c` MRC white |
|---|---|---|---|---|---|---|
| phase impulses | +0.16 / +0.18 | +0.14 / +0.04 | −0.08 | +0.48 / +0.45 | +0.16 / +0.22 | −0.04 |
| channel filter | +0.25 / +0.31 | +0.26 / +0.18 | +0.11 | +1.32 / +1.25 | +1.19 / +1.23 | +1.07 |
| impulses + channel | +0.37 / +0.36 | +0.33 / +0.20 | +0.10 | +1.50 / +1.38 | +1.31 / +1.43 | +1.01 |
| steady black | +0.01 / +0.01 | −0.01 / +0.00 | +0.10 | −0.00 / −0.00 | −0.01 / +0.01 | +0.09 |
| all three | +0.37 / +0.35 | +0.32 / +0.20 | +0.28 | +1.51 / +1.37 | +1.31 / +1.44 | +1.27 |

The old decoder reaches good = 0.5 at 7.5–8.0 dB CNR on the single-antenna clips and at 12.4–13.0 dB on `t_a0c`
(MRC of two antennas, measured against each lane's own power). Steps of 0.5 dB and 6 seeds put the noise of these
numbers at roughly ±0.1 dB.

Natively weak recordings, no noise added (`decode_data`, lines written / rejected, clicks ‰):

| File | old | all three |
|---|---|---|
| `s4_3` | 0 / 0, 26 ‰ | 0 / 0, 25 ‰ |
| `t_a0c` lane 0 | 0 / 98, 37 ‰ | 0 / 93, 37 ‰ |
| `t_a0c` lane 1 | 101 / 26, 4 ‰ | 102 / 25, 3 ‰ |

On the clean recordings, phase impulses changes no pixel (`s8_1`, `s8_6`: 0 samples moved). The channel filter
moves the clean picture by 0.10–0.11 IRE RMS and steady black by 0.47–0.58 IRE RMS.

## What this means

- **Their +2.2 to 3.1 dB does not carry over to our decoder.** On realistic noise the best combination gives
  about +0.3 dB; on white noise about +1.3 to +1.5 dB. Two reasons, both visible in the numbers:
  1. Their baseline was their own `Single samples` spike filter, which their note says is *worse than no filter*
     on a weak link; most of their +2 dB is getting rid of it. Our baseline is a clamp at 2.6 rad plus a line gate
     that drops a line with more than 3 clicks, which does not have that fault.
  2. Our captures are already cut at about ±5.3 MHz by the receiver, so a 6 MHz channel filter has little noise
     left to remove. With white noise (their 20 MHz case is closer to that) the channel filter alone gives
     about +1.2 dB, the same size as their "about 1 dB on top".
- **Phase impulses** helps a single antenna a little and does nothing for MRC (−0.08 dB, within the noise): the
  post-detection combine already removes most one-sample impulses.
- **Steady black** gains nothing measurable here. Our decoder already takes each line's black level from the
  median of the ±4 neighbouring lines, which is the problem steady black solves in their decoder.
- The natively weak files are limited by real 2π clicks and missing sync, not by impulses: the filters change
  them by one line at most.

Recommendation: keep all three off by default. Phase impulses + channel filter are a safe, small gain for the
single-antenna path (clean pictures unchanged within 0.1 IRE); turning them on is the owner's call and should
wait for a measurement on live, weak links where the stream path (not these snapshots) is in use.

## Cost (host only)

Best of 15 decodes on an x86 Xeon at 2.3 GHz, `-O2`, plain C: `s8_1` 2.29 ms → 2.69 (impulses), 3.29 (channel),
3.71 ms (all three); `t_a0c` MRC 2.92 ms → 3.63, 5.17, 5.79 ms. The channel filter costs most because it runs on
every antenna's I/Q in float. **Not measured on the goggles' Cortex-A55**; tinkerglass's llvm-mca figures are for
their integer NEON code and do not apply to this float version.

## Reproduce

```sh
python docs/reports/fm-clicks/click_gain.py               # band-limited noise (about 2 minutes)
python docs/reports/fm-clicks/click_gain.py --noise white
OPTS=3 ./decode_data out.pgm demod/data/s8_1.iq single    # decode_data built as in demod/data/README.md
python demod/fm_ntsc.py out.pgm demod/data/s8_1.iq single --opts 3
```

Open questions: the gain on a live weak link (moving scene, fading, both antennas); the cost on the A55; whether the
stream decoder (`demod/stream/`) should get the same filters. Verified only on the recordings in `demod/data/`; the
firmware version they were taken on is not recorded in that folder's README.
