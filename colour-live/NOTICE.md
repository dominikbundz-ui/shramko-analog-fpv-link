# Licences and notices of colour-live

This folder is free software under the GNU Affero General Public License v3.0 or later (`LICENSES/AGPL-3.0.txt`).
It contains code under GPL-3.0-or-later (AnalG3N), combined with ours under AGPL-3.0 section 13.

| Files | Licence | Notes |
|---|---|---|
| `source/daemon_c1/stream/cvbs_stream.c` (the colour stage, marked blocks) | GPL-3.0-or-later (AnalG3N) inside AGPL-3.0-or-later | ported from AnalG3N v9.1 `sdr/fm_cvbs_demod.c`, commit `2365b05` |
| `source/daemon_c1/` (rest) | AGPL-3.0-or-later; contains OpenDJI code (MIT) | as `release/v0.3.1/source/daemon_r13gw/` |
| `source/writer/` | AGPL-3.0-or-later; contains natartos code (AGPL-3.0-or-later) | as `release/v0.3.1/source/writer/` |
| `tools/`, `README.md`, the picture | AGPL-3.0-or-later | our code, text and recordings |

## Notices we keep

- AnalG3N, https://codeberg.org/yi5/AnalG3N: GPL-3.0-or-later (yi5; files taken unmodified from OpenDJI stay MIT,
  Copyright (c) 2026 LAP87). The NTSC colour stage of `source/daemon_c1/stream/cvbs_stream.c` (burst PLL with crystal
  drift tracking, colour killer, ACC, chroma demodulation, BT.601) is ported from `sdr/fm_cvbs_demod.c` at v9.1, commit
  `2365b05`; every ported block carries the line `Ported from AnalG3N v9.1 sdr/fm_cvbs_demod.c (c) AnalG3N contributors
  (yi5), GPL-3.0-or-later`. Licence text: `LICENSES/AnalG3N-GPL-3.0.txt` (their `LICENSE`).
- tinkerglass-mod-analog, https://github.com/tinkerglass-org/tinkerglass-mod-analog: the colour killer of
  `CVS_BURST_PAIR` 1 / 2 in `source/daemon_c1/stream/cvbs_stream.c` (burst agreement of consecutive lines, votes, the
  two-line reference, the ACC EMA) is re-implemented after `view/fm_cvbs_demod.c` at commit
  `8f1d34b22454f5da540c87a46fb7d7d121500d7b`, a file marked MIT, Copyright (c) 2026 LAP87 and contributors (OpenDJI
  `sdr/`); same licence text as `LICENSES/OpenDJI-MIT.txt`. `CVS_BURST_PAIR` 3 adds the NTSC smoothed-burst switch of
  the same file at commit `bae86d2436886f311a7defcb132ba024c169c86f` (v0.9.0; introduced by MacieGx in `cb0e9f0`),
  still marked MIT, same holder. No file copied. See
  `docs/reports/20-colour/burst-pair-killer.md`.
- OpenDJI, https://github.com/LAP87/OpenDJI: MIT License, Copyright (c) 2026 LAP87 (`LICENSES/OpenDJI-MIT.txt`).
- natartos, https://github.com/grom-labs/natartos: Copyright (c) 2026 grom-labs, AGPL-3.0 (`LICENSES/natartos-NOTICE.txt`).
