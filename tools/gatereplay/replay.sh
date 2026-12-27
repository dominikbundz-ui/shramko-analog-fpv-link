#!/bin/sh
# A recorded flight with the gates drawn over it, as Whoop Gates draws them in the goggles.
#   tools/gatereplay/replay.sh FLIGHT.mp4 LENS_DIR OUT.mp4 [gatereplay fly options]
# LENS_DIR holds the file "lens" from calibrate.sh, made from a recording of the same camera, mode and size.
# Also writes OUT.csv: per frame, whether the whole picture was searched, markers found, gates drawn, depth of the nearest marker along the camera axis (mm).
# SPDX-License-Identifier: AGPL-3.0-or-later
set -eu
IN=${1:?usage: replay.sh FLIGHT.mp4 LENS_DIR OUT.mp4 [options]}; LENS=${2:?}; OUT=${3:?}; shift 3
HERE=$(cd "$(dirname "$0")" && pwd)
size=$(ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of csv=p=0:s=x "$IN")
fps=$(ffprobe -v error -select_streams v:0 -show_entries stream=avg_frame_rate -of csv=p=0 "$IN")
W=${size%x*}; H=${size#*x}
FPS=$(python3 -I -c "from fractions import Fraction as F; print(float(F('$fps')))")
echo "$IN: ${W}x${H} at $FPS fps" >&2
ffmpeg -loglevel error -i "$IN" -vf "fps=$fps" -f rawvideo -pix_fmt gray - |
  "$HERE/gatereplay" fly "$W" "$H" "$FPS" "$LENS/lens" "$@" 2> "${OUT%.*}.csv" |
  ffmpeg -loglevel error -y -i "$IN" -f rawvideo -pix_fmt bgra -s "${W}x${H}" -r "$fps" -i - \
         -filter_complex "[0:v]fps=$fps[v];[v][1:v]overlay=format=auto:shortest=1" -map 0:a? -c:a copy -pix_fmt yuv420p "$OUT"
tail -n 1 "${OUT%.*}.csv" >&2
