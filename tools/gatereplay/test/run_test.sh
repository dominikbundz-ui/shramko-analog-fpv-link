#!/bin/sh
# End-to-end check of gatereplay on a simulated fly-in (no goggles, no recording needed).
#   tools/gatereplay/test/run_test.sh /path/to/tinkerglass [out_dir]
# Passes when a gate is drawn in at least 90 % of the frames and the tag's distance is within 10 % of the truth
# on at least 90 % of the frames with a gate. SPDX-License-Identifier: AGPL-3.0-or-later
set -eu
TG=${1:?usage: run_test.sh /path/to/tinkerglass [out_dir]}
OUT=${2:-$(mktemp -d)}
mkdir -p "$OUT"
HERE=$(cd "$(dirname "$0")" && pwd)
WG="$TG/mods-external/whoopgates"
CAM="$WG/test/camera"
W=640 H=480 FOV=160 FRAMES=90 FPS=30 MARKER=3
"$HERE/../build.sh" "$TG" >/dev/null
cc -O2 -std=gnu11 -w -DTG_HOST -I "$WG/gen" -I "$WG/src" -I "$CAM" -isystem "$WG/third_party/napa" -o "$OUT/synth" \
   "$HERE/synth.c" "$CAM/view.c" "$CAM/noise.c" "$WG/src/print/tag.c" "$WG/third_party/napa/napa_core.c" -lm -lpthread
# the ideal fisheye of view.c: the angle from the middle is r / H * (FOV/2) / hypot(2/3, 1/2), so f = H / that
mkdir -p "$OUT/lens.d"
awk -v w=$W -v h=$H -v fov=$FOV 'BEGIN { per = fov * 3.14159265358979 / 360 / sqrt(4/9 + 1/4); f = h / per;
     printf "%d %d %.10f %.10f %.1f %.1f 0 0\n", w, h, f, f, w / 2, h / 2 }' > "$OUT/lens.d/lens"
"$OUT/synth" $W $H $FOV $FRAMES $MARKER > "$OUT/flight.gray" 2> "$OUT/truth.csv"
"$HERE/../gatereplay" fly $W $H $FPS "$OUT/lens.d/lens" < "$OUT/flight.gray" > "$OUT/overlay.bgra" 2> "$OUT/gates.csv"
python3 -I - "$OUT/truth.csv" "$OUT/gates.csv" <<'PY'
import csv, sys
truth = {int(r[0]): float(r[1]) for r in csv.reader(open(sys.argv[1]))}
rows = [r for r in csv.DictReader(l for l in open(sys.argv[2]) if not l.startswith('#'))]
drawn = [r for r in rows if int(r['gates']) > 0]
close = [r for r in drawn if abs(float(r['nearest_mm']) - truth[int(r['frame'])]) <= 0.10 * truth[int(r['frame'])]]
errs = sorted(abs(float(r['nearest_mm']) - truth[int(r['frame'])]) / truth[int(r['frame'])] for r in drawn)
print(f"frames {len(rows)}, with a gate {len(drawn)}, distance within 10 %: {len(close)}"
      + (f", median distance error {100 * errs[len(errs) // 2]:.1f} %" if errs else ""))
sys.exit(0 if len(drawn) >= 0.9 * len(rows) and len(close) >= 0.9 * len(drawn) else 1)
PY
# the lens back from a simulated recording of the calibration page (needs pdftoppm and numpy; about 2 minutes)
if command -v pdftoppm >/dev/null && python3 -I -c "import numpy" 2>/dev/null; then
  "$HERE/../gatereplay" sheets "A4 0 1 0 0;" "$OUT/gates.pdf" 2>/dev/null
  pdftoppm -r 200 -gray -f 2 -l 2 "$OUT/gates.pdf" "$OUT/page"
  mkdir -p "$OUT/calibrated"
  python3 -I "$HERE/synth_calibration.py" "$OUT"/page*.pgm $W $H $FOV | "$HERE/../gatereplay" calibrate $W $H $FPS "$OUT/calibrated/lens" 2> "$OUT/calibrate.log"
  python3 -I - "$OUT/lens.d/lens" "$OUT/calibrated/lens" <<'PY2'
import sys
true, got = ([float(x) for x in open(p).read().split()] for p in sys.argv[1:])
names = ["fx", "fy", "cx", "cy"]
off = {n: got[i + 2] - true[i + 2] for i, n in enumerate(names)}
print("calibrated lens vs the true one: " + ", ".join(f"{n} {off[n]:+.2f} px" for n in names) + f", k1 {got[6]:+.4f}, k2 {got[7]:+.4f}")
sys.exit(0 if all(abs(off[n]) <= 0.01 * true[2] for n in names) and abs(got[6]) < 0.02 and abs(got[7]) < 0.02 else 1)
PY2
else echo "calibration check skipped: no pdftoppm or numpy"; fi
if command -v ffmpeg >/dev/null; then
  ffmpeg -loglevel error -y -f rawvideo -pix_fmt gray -s ${W}x${H} -r $FPS -i "$OUT/flight.gray" \
         -f rawvideo -pix_fmt bgra -s ${W}x${H} -r $FPS -i "$OUT/overlay.bgra" \
         -filter_complex "[0][1]overlay=format=auto" -pix_fmt yuv420p "$OUT/flight_with_gates.mp4"
  echo "video: $OUT/flight_with_gates.mp4"
fi
