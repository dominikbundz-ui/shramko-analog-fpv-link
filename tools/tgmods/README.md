# tgmods

Offline planner for "Visor for analog + every other tinkerglass mod" and the shared radio hand-over.
Background, results and what depends on Visor's developers: [docs/port/VISOR-PLUS-TINKERGLASS-MODS.md](../../docs/port/VISOR-PLUS-TINKERGLASS-MODS.md).

| File | What |
|---|---|
| `tgmods.py` | `snapshot` (read the public catalog at api.tinkerglass.org), `matrix` (what each mod touches, level A/B/C/X), `plan` (the set without analog video, `requires` resolved, `tg mod plan` command) |
| `catalog-2026-12-27.json` | the catalog snapshot the doc was generated from (latest release of each of 45 repositories; manifests trimmed to id, version, platforms, capabilities, build parts, requires) |
| `radio_claim/radio_claim.h` | who has the Sparrow2 radio: tinkerglass Analog's `service.lock` + `radio` protocol, generalised to a registry of owners |
| `radio_claim/test_radio_claim.c` | host test (`cc -std=c11 -Wall -Wextra -Werror test_radio_claim.c && ./a.out`); also run by `tests/test_tgmods.py` |

Nothing here talks to the goggles. `plan` prints a preview command only.
