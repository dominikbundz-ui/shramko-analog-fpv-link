#!/bin/sh
# The lens of a drone camera from a recording of Whoop Gates' calibration page (the last page of the PDF).
#   tools/gatereplay/calibrate.sh CALIBRATION.mp4 LENS_DIR
# Writes LENS_DIR/lens in Whoop Gates' own format (the same file the goggles keep in the mod's data folder).
# SPDX-License-Identifier: AGPL-3.0-or-later
set -eu
IN=${1:?usage: calibrate.sh CALIBRATION.mp4 LENS_DIR}; LENS=${2:?}
HERE=$(cd "$(dirname "$0")" && pwd)
size=$(ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of csv=p=0:s=x "$IN")
fps=$(ffprobe -v error -select_streams v:0 -show_entries stream=avg_frame_rate -of csv=p=0 "$IN")
W=${size%x*}; H=${size#*x}
FPS=$(python3 -I -c "from fractions import Fraction as F; print(float(F('$fps')))")
mkdir -p "$LENS"
ffmpeg -loglevel error -i "$IN" -vf "fps=$fps" -f rawvideo -pix_fmt gray - | "$HERE/gatereplay" calibrate "$W" "$H" "$FPS" "$LENS/lens"
