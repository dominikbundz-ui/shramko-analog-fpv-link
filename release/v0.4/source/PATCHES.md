# v0.4 source: what is upstream, what we changed, how it is built

## Upstream, pinned

`tinkerglass-analog/` is a copy of tinkerglass `mods/analog/` (view and radio hook) plus the four SDK headers and
`files_lock.h` it includes, from https://github.com/tinkerglass-org/tinkerglass at commit
`f5042f0e659ed44044d432cf1161fec74ce1bbb6`. The vendoring commit (`db40af6` on `feat/v0.4-merge`) is byte-for-byte
upstream; `.gitattributes` keeps it LF. `view/screen.c`, `view/view.c` and `hook/hook.c` were compared by SHA-256
against the upstream files at that commit.

Licences: tinkerglass is AGPL-3.0 (`LICENSE.tinkerglass`, Copyright (c) 2026 Zuim). Its `NOTICE.tinkerglass` carries
the notices of toolya (grom-labs, AGPL-3.0 with a section 7(b) attribution term: "toolya — https://toolya.dev") and
natartos (grom-labs, AGPL-3.0); `view/LICENSE.OpenDJI` is the MIT licence of the OpenDJI code inside (Copyright (c)
2026 LAP87). We keep all of them, and `analog_view version` prints the attribution, as toolya's 7(b) term asks.

## Our changes (all of them: `tinkerglass-shramko.patch`, 4 files, +63 lines)

Every change is behind `#ifdef SHRAMKO_STANDALONE`; without that define the files build as upstream.

| File | Change | Why |
|---|---|---|
| `sdk/tg_contract.h` | `TG_PATH_*` roots moved to `/data/local/tmp/shramko-v04/...` | Volatile only: no tinkerglass data folders on the goggles; our stop removes the one folder |
| `view/screen.c` | `lease_take()`/`lease_give()` become no-ops | The display lease is a tinkerglass hub protocol; without the hub there is nobody to ask, and our goggles lock already makes us the only user |
| `view/screen.c`, `view/screen.h` | `screen_panel()`: reads the panel mode and timing; if the mode is still `MODE_OWN` (1000) it sets the panel's default (0) | Our stop path: after a killed run DJI would set 0 Hz and its media service crashes. A clean run already puts the mode back; this is the check and the repair |
| `view/view.c` | verbs `panel` (above) and `version` (prints the attribution) | Called by `analog_v04.sh` |

Not changed: the radio hook, its sentinel check (it refuses unless the radio's start slot and band table hold the
stock words), the image loader, the decoder, the scan, the writer.

## Decoder A/B options (DSP review; not in `tinkerglass-shramko.patch`)

For an A/B test of the live decoder on firmware 01.00.1600 (v0.5.2 'try' runs this `view/` code as tinkerglass's
`mods/analog/bin/analog_view`). Everything is off unless asked for, so the stock builds do not change:
`-O3 -DCVBS_OUT_YUV` (NDK r27d, no `SHRAMKO_STANDALONE`) rebuilds the
tinkerglass f5042f0 bundle's `analog_view` byte for byte (SHA-256 `262c413d…4a5c`), and `build_v04.sh` still gives
the `analog_view` in `../SHA256SUMS.txt`.

| Option | What | Measured offline |
|---|---|---|
| `CVBS_CLICK_DEFAULT` (default `CVBS_CLICK_SPIKES`, the stock value) | `fm_cvbs_init()`'s click filter (review B7) | The live view sets its own from `settings.c` (`click_filter`, default `Phase impulses`) right after init, so the macro does not change the picture. It does change the channel search (`scan.c` `video()`, run as `analog_view scan`), which uses no settings: with `CVBS_CLICK_IMPULSES` its hsync_count and frequency offset differed from stock on 23 of 23 recorded and synthetic inputs. Keep the default for an A/B; changing it is a separate decision |
| `-DCVBS_SYNC_THR_SWITCH` | runtime key `sync_threshold_gain=1.0` (exactly `1.0` or `1`) in `analog.conf` (read every second): the locked sync slicer threshold takes each clean line's sync/blanking midpoint instead of `0.75 old + 0.25 new` (review S5). Absent or any other value: 0.25, the stock arithmetic | synthetic H-start error, gain 0.25 to 1.0: level wander −40 % (14.5 dB), −22 % (7 dB); flat +1 to +4 % (14.5 to 5 dB), −3 % at 4 dB |
| `-DCVBS_ATAN_TERMS=3 -DCVBS_ATAN_NEWTON=1` | 3-term atan plus one FRECPS step (review rank 11) | atan rms 3.5e-3 → 4.4e-4 rad. **I/Q entry points only**: `analog_view` feeds phase bytes (`fm_cvbs_process_phase8`), so its binary is the same with or without these |

An A/B binary is a new binary: it needs its own `SHA256SUMS.txt` entry and does not pass v0.5.2's pinned-bundle checks.
With `-O3 -DCVBS_OUT_YUV -DCVBS_SYNC_THR_SWITCH` (NDK r27d) it is SHA-256 `56c08b5f184325402a1925752d485c13bc9f4a703e70bfc6618d656bb1654412`, 161128 bytes; its channel search
is the stock one, because the click default is unchanged and the new key is read only by the live view.

## GUI hide (`gui_hide/shramko_gui.c`, a separate library, not in the patch)

DJI's home screen is opaque and covers the video plane, and only the process that owns a display plane may change its
blending. `libshramko_gui.so` is adapted from tinkerglass `device/core/display/display.c` at the same commit
(AGPL-3.0-or-later, Copyright (c) 2026 Zuim): the entry detour of `duss_hal_display_push_frame`, the GUI plane
capture and global alpha 0. `analog_v04.sh` preloads it into a `dji_glasses` that it starts for the session; the stop
path starts the stock service again. It writes only under `/data/local/tmp/shramko-v04/run`.

## Build (`build_v04.sh`)

- Android NDK r27d (`Pkg.Revision 27.3.13750724`), Windows host. Zip SHA-256
  `82094f53e66a76b6a9ec4fc35a5076091a92de3b91d13c5d4a7cfdb226304c59` (SHA-1 `56607cbccd3642d4a1991f6bb3114a00f884f426`
  as published on the NDK downloads wiki).
- `analog_view`: clang `--target=aarch64-linux-android28`, `-O2` (`-O3` for the decoder units as upstream), PIE,
  RELRO/now, stack protector, `_FORTIFY_SOURCE=2`, `--build-id=none`, stripped, build paths mapped away. The script
  refuses a result with a dependency other than libc/libdl/libm, with text relocations, or with a build path inside.
- `radio_hook.bin`: clang `--target=armv7em-none-eabi -mcpu=cortex-m7 -mthumb`, `-Werror`, `ld.lld -T hook.ld`,
  `llvm-objcopy -O binary`; must be at most 24576 bytes (the hook slot); it is 24160.
- `libshramko_gui.so`: the same clang and target, shared library, stripped; the script refuses it without the
  `duss_hal_display_push_frame` export.
- Two builds in a row give the same bytes. SHA-256 in `../SHA256SUMS.txt` and pinned in `../analog_v04.sh`.

## PC check (`replay/replay_ph.c`)

Feeds our PHS1 phase recordings to the unmodified decoder (`fm_cvbs_demod.c`, `settings.c` with defaults) and writes
the fields as PPM. Build with any C11 compiler, e.g. `python -m ziglang cc -O2 -std=gnu11 -DCVBS_OUT_YUV -I
tinkerglass-analog/view -o replay_ph replay/replay_ph.c tinkerglass-analog/view/fm_cvbs_demod.c
tinkerglass-analog/view/settings.c`. Results are in the v0.4 pull request.
