# TGFLY: the line and field flywheel from tinkerglass, in the streaming decoder

Decoder bit `CVS_R7_TGFLY` (`0x80` of `cvbs_stream_r7`, the daemon's `dec7`) in [`cvbs_stream.c`](cvbs_stream.c). It is
**off by default**: with the bit clear the decoder gives exactly the output of the release v0.3.1 decoder (test
`test_off_is_the_release_decoder`). Ported on 2026-12-18 from
[tinkerglass-mod-analog](https://github.com/tinkerglass-org/tinkerglass-mod-analog) commit `8f1d34b`,
`view/fm_cvbs_demod.c` (MIT, see [`LICENSE.fm_cvbs_demod-MIT.txt`](LICENSE.fm_cvbs_demod-MIT.txt)) and its `SYNC.md`.
Not tried on the goggles yet.

## What it changes

| | v0.3.1 decoder (`dec7=64`) | with TGFLY (tinkerglass constants) |
|---|---|---|
| Line sync window, locked | nearest edge within ±0.08 line (±5.1 µs) | ±1 µs of the predicted line start |
| Phase / period update | 0.25 / 0.02 of the error (0.125 / 0.01 after 64 confident lines) | 0.15 / 0.01 of the error, times q² / q⁴, where q is the share of recent lines with a sync in the window (1/16 IIR); nothing moves while q < 0.5. The period gain falls over ~1000 lines (floor 1/16) |
| Line period limit | ±3 % of nominal | ±250 ppm of the nearer standard (cameras run on crystals) |
| Missing line syncs | 16 misses (48 with COAST) unlock; the decoder stops drawing and re-acquires | the line is drawn on the prediction, flagged `CVBS_LF_NOISY`; the lock is given up only after 2000 lines (0.13 s) with q < 0.4 |
| Another line phase (camera or VTX restart) | unlock, then a 6-line acquisition | 6 sync-wide (3.5-6.5 µs) pulses outside the window, at most 3 lines apart, agreeing within 1 µs (18 when half a line off: the vertical interval). Then the field phase is dropped and the next field sync sets it |
| Field sync at another phase | taken after 2 in a row (or at once after a loss of the line lock) | taken after 3 in a row agreeing on it (2 when q > 0.8), or at once after a loss of the line phase |
| Slicer level | learnt from every line with a sane sync height | only from lines whose sync was found, while q ≥ 0.5 |

One change is ours, not tinkerglass's: the q ≥ 0.5 condition on the slicer level. Without it, in 48 ms of dead air
a noise pulse landed in the window now and then, the levels measured around it walked the slicer above blanking, and
the decoder then locked onto the front porch: 30 bad fields of 34 in the dropout scenario. Tinkerglass resets its
slicer after 10 missed lines instead; this decoder has no running fallback level while it tracks.

The GAPW rule of v0.3.1 (the first edge after a stream hole is searched within ±0.42 line) is kept as it is.

## Measured (2026-12-18)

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
| [`cvbs_stream.c`](cvbs_stream.c), [`cvbs_stream_impl.h`](cvbs_stream_impl.h), [`cvbs_stream.h`](cvbs_stream.h) | The decoder: the release v0.3.1 copy (first commit) plus TGFLY (`tg_clamp`, `tg_edge`, the TGFLY branch of `v_event`) |
| [`cvs_replay.c`](cvs_replay.c) | Host replay: int8 phase file in, one line per decoded row out, with holes and any chunk size |
| [`flywheel_bench.py`](flywheel_bench.py) | The measurement above |
| [`../../tests/test_cvbs_stream_tgfly.py`](../../tests/test_cvbs_stream_tgfly.py) | Off = release decoder; chunk size does not matter; edge of range has no bad field; a restart is followed |

To try it on the goggles the daemon has to be rebuilt with this `cvbs_stream.c` and started with `dec7=192`; the
release start scripts pass `dec7=64`.
