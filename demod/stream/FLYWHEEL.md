# TGFLY: the line and field flywheel from tinkerglass, in the streaming decoder

Decoder bit `CVS_R7_TGFLY` (`0x80` of `cvbs_stream_r7`, the daemon's `dec7`) in [`cvbs_stream.c`](cvbs_stream.c). It is
**off by default**: with the bit clear the decoder gives exactly the output of the release v0.3.1 decoder (test
`test_off_is_the_release_decoder`). Ported on 2026-12-18 from
[tinkerglass-mod-analog](https://github.com/tinkerglass-org/tinkerglass-mod-analog) commit `8f1d34b`,
`view/fm_cvbs_demod.c` (MIT, see [`LICENSE.fm_cvbs_demod-MIT.txt`](LICENSE.fm_cvbs_demod-MIT.txt)) and its `SYNC.md`;
updated on 2026-12-24 to the rules of tinkerglass **v0.9.0** (commit
[`bae86d2`](https://github.com/tinkerglass-org/tinkerglass-mod-analog/commit/bae86d2436886f311a7defcb132ba024c169c86f)),
see [Rev 2](#rev-2-2026-12-24-tinkerglass-v090). Not tried on the goggles yet.

## What it changes

| | v0.3.1 decoder (`dec7=64`) | with TGFLY (tinkerglass constants) |
|---|---|---|
| Line sync window, locked | nearest edge within ±0.08 line (±5.1 µs) | ±1 µs of the predicted line start |
| Phase / period update | 0.25 / 0.02 of the error (0.125 / 0.01 after 64 confident lines) | 0.15 / 0.01 of the error for the first 64 line syncs after a lock, then **1/16 / 0.004** (rev 2; rev 1: 0.15 / 0.01 throughout), times q² / q⁴, where q is the share of recent lines with a sync in the window (1/16 IIR); nothing moves while q < 0.5. The period gain falls over ~1000 lines (floor 1/16) |
| Edge timing | the slicer's crossing (1 µs box mean against the slicer level) | rev 2: the slicer decides whether a pulse in the window is a line sync; its timing comes from the line's own levels (front porch, sync tip and the area between them) |
| Vertical interval | its pulses steer the loop like any line sync | rev 2: once the field phase is known, the pulses of field lines < 10 and of the last 5 before the next field sync move nothing |
| Line period limit | ±3 % of nominal | ±250 ppm of the nearer standard (cameras run on crystals); rev 2: of the detected standard for 0.5 s after a long lock on it |
| Missing line syncs | 16 misses (48 with COAST) unlock; the decoder stops drawing and re-acquires | the line is drawn on the prediction, flagged `CVBS_LF_NOISY`; the lock is given up only after 2000 lines (0.13 s) with q < 0.4 |
| Another line phase (camera or VTX restart) | unlock, then a 6-line acquisition | 6 sync-wide (3.5-6.5 µs) pulses outside the window, at most 3 lines apart, agreeing within 1 µs (18 when half a line off: the vertical interval). Then the field phase is dropped and the next field sync sets it |
| Field sync at another phase | taken after 2 in a row (or at once after a loss of the line lock) | taken after 3 in a row agreeing on it (2 when q > 0.8), or at once after a loss of the line phase |
| Slicer level | learnt from every line with a sane sync height | only from lines whose sync was found, while q ≥ 0.5 |

One change is ours, not tinkerglass's: the q ≥ 0.5 condition on the slicer level. Without it, in 48 ms of dead air
a noise pulse landed in the window now and then, the levels measured around it walked the slicer above blanking, and
the decoder then locked onto the front porch: 30 bad fields of 34 in the dropout scenario. Tinkerglass resets its
slicer after 10 missed lines instead; this decoder has no running fallback level while it tracks.

The GAPW rule of v0.3.1 (the first edge after a stream hole is searched within ±0.42 line) is kept as it is.

## Rev 2 (2026-12-24): tinkerglass v0.9.0

Upstream moved 147 commits past `8f1d34b` by 21 December and tagged v0.7.0, v0.8.0, v0.8.1 and v0.9.0 (24 December).
Two of those commits change the flywheel in `view/fm_cvbs_demod.c` (still MIT, same notice); the other changes to that
file are picture (`weak_picture`, `steady_black`) or speed (`2e9c5f4`: the same slicer, fewer tests per sample), and
nothing in it moved after `c48da07`. Read in the upstream git history, not run:

- [`c48da07`](https://github.com/tinkerglass-org/tinkerglass-mod-analog/commit/c48da07408bba5a414bfa3a6857d2e85c5a4cfc8)
  (Benedikt Kleiner, PR #37, 20 Dec), "follow line syncs more calmly, and time them by their own line's levels":
  `CVBS_H_ALPHA` 0.15 → 0.0625 and `CVBS_H_BETA` 0.01 → 0.004 after the first `CVBS_H_FAST` = 64 line syncs of a
  lock; `in_vertical()`; `own_edge()`. `SYNC.md` "Left to right (2026-12-20)": on a recording from the goggles (NTSC,
  strong signal, 0.8 s) the lines swayed by 3.1 samples down the field, now 0.8; at −83 dB lines more than 1 pixel off
  sideways 3.4 % / 4.4 % → 0.5 % / 1.0 %. These are tinkerglass's measurements on their unit, not ours.
- [`356da85`](https://github.com/tinkerglass-org/tinkerglass-mod-analog/commit/356da85ccbb245bbf3176ad6699cb9b372f376f6)
  (MacieGx, 18 Dec), "keep the line period of the detected standard after noise": `CVBS_STD_HOLD` = 8000 lines.

How they are carried over (`CVS_TG_REV` 2, the default; `-DCVS_TG_REV=1` builds the 8f1d34b rules for A/B):

| tinkerglass | here | difference |
|---|---|---|
| `CVBS_H_ALPHA/BETA`, `CVBS_H_FAST(_ALPHA/_BETA)` | `CVS_TG_ALPHA2/BETA2`, `CVS_TG_FAST` | none; counted in `tg_lines`, which restarts at every lock and new line phase |
| `in_vertical()`: `cur_line < 10` or `> vs_frac + v_len − 5` | `tg_in_vertical()`: line within field (as `do_line` places rows) < 10 or > NL/2 − 5 | our line 0 is the start of the broad run that set the field phase; theirs is where their field sync was found. Both near the first broad pulse |
| `own_edge()`: porch 18..6 samples before, tip 6..32 after, area ±6 around the slicer's edge; kept if within 5 samples of it and the step is 0.5..1.5 sync heights | `tg_own_edge()`: the same windows (scaled with the rate) | **ours**: the area is taken a second time around the first result when that is more than 3 samples from the centre, and the result is kept within **10** samples of the slicer's edge, not 5. Our slicer's level follows a 9-line median and then 1/64 per line, so under a swinging level its crossing is up to ~6 samples off: with tinkerglass's single pass and 5-sample limit, 18 % of the lines fell back to the slicer and the picture still bent by 6.8 samples (25 dB sway scenario below) |
| `std_hold` in lines, counted down in `line_done` | `tg_hold_until`, a sample position (8000 lines ahead) | ours also counts while the line lock is lost, where this decoder runs no line events; that is what "for half a second" means |

### Measured (2026-12-24, offline)

Same bench and scoring as below, plus three columns that tinkerglass's `c48da07` uses: **line to line** = rms of the
difference of the line-start error between neighbouring lines (to a fraction of a sample: `cvs_replay` now prints the
decoder's own line start, not only the rounded `sample_index`); **sway** = the mean error per 10-row band, max − min
(their `level_is_no_timing` test); **top** = rows 3–12 against rows 133–232 (their `loose_vertical_interval`). Two new
generator options model their two test cameras: `--sway` (the level swings once per field, peak to peak in sync
heights; 0.85 as on their recording) and `--vi-late` (the vertical interval's pulses late, in µs). Seeds 1 / 2, in
samples (≈ 0.8 pixel each):

| Scenario | Bad fields v0.3.1 → rev 1 → rev 2 | Line to line rev 1 → rev 2 | Sway rev 1 → rev 2 | Top rev 1 → rev 2 |
|---|---|---|---|---|
| clean (25 dB) | 0 → 0 → 0 | 0.015 → 0.012 | 0.01 → 0.01 | 0.00 → 0.00 |
| weak (9 dB + clicks) | 0 → 0 → 0 | 0.092 / 0.100 → 0.062 / 0.064 | 0.10 / 0.09 → 0.07 / 0.12 | −0.04 → −0.01 |
| deep fades 20 dB | 23 / 21 → 5 / 0 → **6 / 1** | 0.28 → 0.13 | 0.78 / 0.51 → 0.38 / 0.48 | 0.35 / 0.08 → 0.13 / 0.04 |
| dropouts (48 ms dead) | 9 / 14 → 2 / 0 → **0 / 0** | 0.153 / 0.170 → 0.072 / 0.080 | 0.40 / 0.28 → 0.12 / 0.22 | 0.04 → −0.02 |
| stream holes ×20 | 0 → 0 → 0 | 0.036 → 0.026 | 0.03 → 0.06 | 0.00 → −0.02 |
| edge of range | 29 / 5 → 0 / 0 → 0 / 0 | 0.30 / 0.37 → 0.14 / 0.15 | 0.70 / 1.38 → 0.34 / 0.83 | 0.28 / 0.19 → 0.17 / −0.10 |
| 5 transmitter restarts | 5 / 4 → 0 / 0 → 0 / 0 | 0.056 → 0.041 | 0.07 → 0.06 / 0.08 | 0.02 → −0.02 |
| **level sway 0.85, 25 dB** | 0 → 0 → 0 | 0.098 → 0.011 | **11.6 → 0.03** | 9.1 → 0.00 |
| **level sway 0.85, 9 dB** | 0 → 0 → 0 | 0.13 → 0.07 | **11.6 → 0.8** | 9.0 → 0.47 |
| **level sway 0.85, 5 dB** | 30 / 31 → 3 / 1 → **0 / 0** | 0.33 → 0.16 | **11.9 → 3.0 / 3.2** | 8.8 / 8.5 → 2.0 / 1.8 |
| vertical interval 0.5 µs late | 0 → 0 → 0 | 0.022 → 0.013 | 0.13 / 0.12 → 0.05 / 0.01 | 0.14 → 0.07 / 0.02 |

The full table (also v0.3.1's clean bits `0x7f`, and rev 2 with the slicer's edge, `-DCVS_TG_OWN=0`, which is
tinkerglass's "calmer loop" column) is printed by the bench. What it shows, against tinkerglass's own numbers:

- **Line to line**: the calmer loop alone halves it (clean 0.015 → 0.006, 9 dB 0.092 → 0.038); the line's own levels
  give some of that back in noise (0.012, 0.062). Tinkerglass saw the same order: 0.049 → 0.020 → 0.022 at 25 dB,
  0.26 → 0.106 → 0.125 at 8 dB. All far below one pixel.
- **Sway**: a swinging level bends this decoder's picture much more than tinkerglass's (11.6 samples against their
  3.1), because its slicer level follows later; the calmer loop alone does nothing for it (11.3). Timing each edge from
  its own line takes it to 0.03 at 25 dB, 0.8 at 9 dB, 3 at 5 dB (where about 13 % of the line events get no edge timed from the line's own levels: missed, or
  fallen back to the slicer's).
  v0.3.1's `RELEVEL` bit (`0x01`, in the clean bits) also halves it (6.1), by moving the level, not the timing.
- **Vertical interval**: here the late pulses bend the top by only 0.14 samples with rev 1 (tinkerglass: 0.69); rev 2
  0.07 / 0.02.
- **Deep fades: slightly worse.** 5 → 6 and 0 → 1 bad fields, 922 → 1219 and 0 → 33 lines off by more than 8 samples.
  The calmer loop takes 22 lines instead of 12 to follow the line phase after a fade (tinkerglass measured the same
  22 vs 12). Everything else is equal or better.
- **Our recordings** (10.9 ms, lines only): `t_a0c` lane 1 straightness 0.60 → 0.19 samples, MRC 1.43 → 0.46, lane 0
  0.57 → 0.53, `s8_6` 0.07 → 0.07, no line off by more than 8 samples with either rule. Against the slicer grid `s8_6`
  reads 0.34 → 0.70: rev 2's line starts lie on a straight line as before (0.07), but with a period 22 ppm shorter than
  the grid's (rev 1: 10 ppm), a ramp of about 2.4 samples over the 114 lines. Which period is right cannot be told
  without a truth: the grid comes from a slicer, and a level that drifts within the clip tilts a slicer's crossings,
  which is the very effect the line's own levels remove. Not a sway measurement: no recording holds a field.
- **CPU** (PC, x86 `-O2`, edge-of-range signal): 5.3 → 5.4 ns/sample (+2–3 %), three runs each.

To reproduce tinkerglass's real-camera numbers (sway, lines more than 1 pixel off at −83 dB) on our side still needs a
stream recording of ≥ 0.5 s from the goggles, which is not made here (offline work only).

## Measured (2026-12-18, rev 1)

`python -X utf8 -I demod/stream/flywheel_bench.py --seed N`. Scoring as in tinkerglass `SYNC.md`: a line is bad when
its start is more than 8 samples off the true grid or it is drawn in the wrong row; a field is bad with more than 10
bad lines. "Before" is the v0.3.1 ring-C setting `dec7=64` (GAPW), "after" is `dec7=192` (GAPW + TGFLY).

### Our recordings ([`../data`](../data/README.md)): no field can be counted

Every recording in `demod/data` is a ring snapshot of 10.9 ms (≈172 lines, `b5_0c` 86); a 525-line NTSC frame has
two fields of 262.5 lines. **No recording holds even one whole field, so the "bad fields before → after" of
tinkerglass (their `weak1` 23 → 0 and `weak2` 12 → 0) cannot be measured on our data.** The `raw-2026-12-11` dumps
are 2-4 ms and mostly noise or the overload collapse. Lines only, against a grid fitted to each file's own sync
edges (an independent slicer):

| File | Lane | Lines drawn | Off > 8 samples, before → after | Jitter rms (samples), before → after |
|---|---|---|---|---|
| `s8_6` | – | 114 | 0 → 0 | 0.41 → 0.43 |
| `t_a0c` | 0 (the noisy lane) | 103 | **20 → 0** | 2.92 → 1.19 |
| `t_a0c` | 1 | 103 | **8 → 0** | 1.74 → 0.68 |
| `t_a0c` | MRC | 103 | 0 → 0 | 1.98 → 1.54 |

No line was in a wrong row with either setting. `s8_1` and `s4_3` give no line with either setting. The stream
decoder needs ~1 ms for its level histogram, 6 lines to lock, and places rows only after a vertical sync (`cvbs_snap`
also places the lines before it). In `s8_1` it locks and sees the V-sync, but the clip ends before the first active
row after it. `s4_3` (overloaded) has no V-sync and loses the line lock once.

### Synthetic, 33-40 fields each, exact truth ([`../synth/gen_iq.py`](../synth/README.md))

NTSC, 15.36 MS/s, one lane, the camera 20 ppm off; two seeds.

| Scenario (`gen_iq.py` arguments) | Bad fields, seed 1 | Bad fields, seed 2 | Lines in a wrong row, seed 1 | Lines off > 8 samples, seed 1 |
|---|---|---|---|---|
| clean (`--cn-a 25`) | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 |
| weak (`--cn-a 9 --clicks 2000`) | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 |
| deep fades (`--cn-a 14 --fades 3 --fade-depth 20`) | **23 → 5** | **21 → 0** | 0 → 0 | 2347 → 926 |
| dropouts (`--cn-a 16 --scan --scan-period 0.12`: 48 ms dead, 24 ms at −12 dB) | **9 → 2** | **13 → 0** | 0 → 0 | 262 → 174 |
| stream holes (`--cn-a 16 --holes 20`) | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 |
| edge of range (`--cn-a 7 --clicks 800 --fades 2 --fade-depth 12`) | **29 → 0** | **5 → 0** | 476 → 0 | 2735 → 0 |
| 5 transmitter restarts (new line phase, `--cn-a 12 --clicks 200`) | **5 → 0** | **4 → 0** | 65 → 15 | 0 → 0 |

The full tables (lines drawn, jitter, good lines out of the true active rows, and the decoder bits `0x7f` of the
v0.3.1 "clean" mode for comparison) are printed by the bench. The clean-mode bits are no better than `dec7=64` on these
scenarios (dropouts 9 → 21 bad fields).

What this does not show:

- **No real multi-field recording.** The synthetic model has fades, clicks, dropouts and restarts, but not the Wi-Fi
  beacon bursts tinkerglass found every ~102 ms at −87 dB. To repeat their measurement on our data, record ≥ 0.5 s of
  the stream (`CMD_IQ_STREAM_PH` chunks, `stream_ph.h`) at the edge of range and run the bench's recording path on it.
- **Coverage is set by acquisition, not by the flywheel.** In the seed-2 edge-of-range run both settings draw only
  1141 of 7912 rows: the decoder took most of the clip to acquire. TGFLY does not touch acquisition.
- **Lines drawn in dead air.** TGFLY keeps drawing through a dropout (flagged `CVBS_LF_NOISY`), where v0.3.1 stopped
  after 16 lines. The rows are in the right place but hold noise; whether the display writer keeps the older row for
  `NOISY` lines (tinkerglass's `hold_lost_lines`) is not checked here.
- **CPU on the goggles: not measured.** On the PC (x86, `-O2`) the decoder costs 3.2-3.6 ns/sample either way on
  the edge-of-range signal and about 10 % more with TGFLY in dead air (the candidate search covers the whole line when
  no sync is in the window). The budget on one A55 core is 40 ns/sample (`README.md`).

## Files

| File | What |
|---|---|
| [`cvbs_stream.c`](cvbs_stream.c), [`cvbs_stream_impl.h`](cvbs_stream_impl.h), [`cvbs_stream.h`](cvbs_stream.h) | The decoder: the release v0.3.1 copy (first commit) plus TGFLY (`tg_clamp`, `tg_edge`, the TGFLY branch of `v_event`; rev 2: `tg_own_edge`, `tg_in_vertical`) |
| [`cvs_replay.c`](cvs_replay.c) | Host replay: int8 phase file in, one line per decoded row out, with holes and any chunk size |
| [`flywheel_bench.py`](flywheel_bench.py) | The measurement above |
| [`../../tests/test_cvbs_stream_tgfly.py`](../../tests/test_cvbs_stream_tgfly.py) | Off = release decoder; chunk size does not matter; edge of range has no bad field; a restart is followed; rev 2: a swinging level does not bend the picture |

To try it on the goggles the daemon has to be rebuilt with this `cvbs_stream.c` and started with `dec7=192`; the
release start scripts pass `dec7=64`.
