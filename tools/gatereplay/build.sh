#!/bin/sh
# Builds gatereplay against a Whoop Gates checkout inside a tinkerglass checkout, for this computer (not the goggles).
#   tools/gatereplay/build.sh /path/to/tinkerglass            (its mods-external/whoopgates at v0.2.4)
# Output: tools/gatereplay/gatereplay. SPDX-License-Identifier: AGPL-3.0-or-later
set -eu
TG=${1:?usage: build.sh /path/to/tinkerglass}
WG="$TG/mods-external/whoopgates"
HERE=$(cd "$(dirname "$0")" && pwd)
[ -f "$WG/mod.json" ] || { echo "no Whoop Gates checkout at $WG" >&2; exit 1; }
version=$(sed -n 's/^  "version": "\(.*\)",$/\1/p' "$WG/mod.json")
[ "$version" = "0.2.4" ] || echo "warning: Whoop Gates $version; this tool was checked with 0.2.4" >&2
SRC="$WG/src"
# The mod's code that finds, follows and draws the gates, and calibrates the lens; not what talks to the goggles'
# display, DJI's AR service, the console or the printer.
UNITS=$(cd "$SRC" && ls see/markers/*.c see/picture/half.c see/picture/torn.c lens/*.c course/*.c draw/*.c print/sheet.c print/pdf.c print/tag.c print/request.c \
        fly/follow/flight.c fly/follow/follow.c fly/follow/track.c fly/display/tubes.c fly/run/cost.c fly/run/clock.c)
set --
for u in $UNITS; do set -- "$@" "$SRC/$u"; done
OBJ=$(mktemp -d)
trap 'rm -rf "$OBJ"' EXIT
INC="-I $WG/gen -I $SRC -isystem $WG/third_party/napa -isystem $TG/device/sdk -isystem $TG/device/runtime/common"
# not ours: NAPA and the platform's runtime, without our warnings
cc -O2 -std=gnu11 -w -DTG_HOST -ffp-contract=off $INC -c "$WG/third_party/napa/napa_core.c" -o "$OBJ/napa.o"
cc -O2 -std=gnu11 -w -DTG_HOST $INC -c "$TG/device/runtime/common/tgc.c" -o "$OBJ/tgc.o"
cc -O2 -std=gnu11 -Wall -Wextra -Werror -DTG_HOST -ffp-contract=off $INC \
   -I "$HERE" -o "$HERE/gatereplay" "$HERE/gatereplay.c" "$HERE/figure.c" "$@" "$OBJ/napa.o" "$OBJ/tgc.o" -lm -lpthread
echo "built $HERE/gatereplay (Whoop Gates $version)"
