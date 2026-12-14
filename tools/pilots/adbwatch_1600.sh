#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# adbwatch_1600.sh - why does adb (Goggles Link service mode) disappear on Goggles 3 with Visor installed?
#
#   ANALOG_GGL_SETUP='D:\path\ShramkoGogglesLink-Setup-1.7.0.exe' bash tools/pilots/adbwatch_1600.sh <v0.5.3 folder> [seconds]
#
# READ-ONLY on the goggles, apart from the service mode itself (DUML 0x64 through the release's own
# `analog_menu.ps1 status`, adb until power-off, nothing on their disk). Over adb it only reads: ps, getprop, uptime,
# logcat (dump + stream), dmesg. It never pushes, writes, setprops, kills or restarts anything.
# It writes only on this PC: WD_OUT (default $HOME/test1600/adbwatch-<time>) and one .tar.
# Exit codes: 0 adb survived the whole time, 2 adb lost or the goggles restarted (event captured), 1 stopped,
# 3 refused / usage.
set -u
export MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*'
REL=${1:-}; DUR=${2:-240}
[ -n "$REL" ] && [ -f "$REL/analog_menu.ps1" ] || { echo "Użycie: bash adbwatch_1600.sh <folder v0.5.3 z analog_menu.ps1> [sekundy]"; exit 3; }
case "$DUR" in ''|*[!0-9]*) echo "sekundy: liczba"; exit 3;; esac
[ -n "${ANALOG_GGL_SETUP:-}" ] || { echo "Ustaw ANALOG_GGL_SETUP na ścieżkę instalatora Goggles Link 1.7.0 (Windows, np. 'D:\\ANALOG\\ShramkoGogglesLink-Setup-1.7.0.exe')."; exit 3; }
REL=$(cd "$REL" && pwd)
OUT=${WD_OUT:-$HOME/test1600/adbwatch-$(date +%Y%m%d-%H%M%S)}
[ -e "$OUT" ] && [ -n "$(ls -A "$OUT" 2>/dev/null)" ] && { echo "Folder $OUT nie jest pusty."; exit 3; }
mkdir -p "$OUT" || exit 3
if [ -z "${FP_ADB:-}" ]; then
  if command -v cygpath >/dev/null 2>&1 && [ -n "${LOCALAPPDATA:-}" ]; then
    FP_ADB="$(cygpath -u "$LOCALAPPDATA")/ShramkoAnalogFPVLink/tools/adb/platform-tools/adb.exe"
  else FP_ADB=adb; fi
fi
A=$FP_ADB
[ -x "$A" ] || command -v "$A" >/dev/null 2>&1 || { echo "Brak adb: $A (najpierw uruchom raz analog_menu.ps1 status)"; exit 3; }
timeout --version 2>/dev/null | grep -q coreutils || { echo "Potrzebny timeout z coreutils (MSYS2)."; exit 3; }
PS=${FP_POWERSHELL:-}
if [ -z "$PS" ]; then
  if command -v powershell.exe >/dev/null 2>&1; then PS=powershell.exe
  else PS=/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe; fi
fi
LOG="$OUT/watch-log.txt"
say() { echo "$(date +%H:%M:%S) $*" | tee -a "$LOG"; }
stop() { say "STOP: $*"; pack; exit 1; }
T0=$(date +%s)
pack() { tar -cf "$(dirname "$OUT")/wyniki-$(basename "$OUT").tar" -C "$(dirname "$OUT")" "$(basename "$OUT")" 2>/dev/null \
  && say "Wyślij plik: $(dirname "$OUT")/wyniki-$(basename "$OUT").tar"; }
ndev() { timeout 20 "$A" devices 2>/dev/null | tr -d '\r' | grep -c "$(printf '\t')device$"; }

say "adbwatch_1600.sh  release: $REL  wyniki: $OUT  czas: ${DUR}s"
say "adb: $("$A" version 2>&1 | head -1 | tr -d '\r')"
if tasklist 2>/dev/null | grep -qiE 'DJI Assistant|DJIService'; then stop "DJI Assistant 2 działa. Zamknij go."; fi
cat > "$OUT/usb_list.ps1" <<'PS1'
try { $d = @(Get-PnpDevice -PresentOnly -ErrorAction Stop | Where-Object { $_.InstanceId -match 'VID_2CA3' }) }
catch { 'ERROR: ' + $_.Exception.Message; exit 1 }
'DJI USB devices: ' + $d.Count
foreach ($x in ($d | Sort-Object FriendlyName, Class)) {
  $n = ([string]$x.FriendlyName) -replace '-[0-9A-Za-z]{6,}$', '-<serial>' -replace '\b[0-9A-Z]{10,}\b', '<id>'
  '{0} | class {1} | {2} | driver {3} | problem {4}' -f $n, $x.Class, $x.Status, $x.Service, $x.Problem
  $h = (Get-PnpDeviceProperty -InstanceId $x.InstanceId -KeyName DEVPKEY_Device_HardwareIds -ErrorAction SilentlyContinue).Data
  foreach ($i in $h) { '    ' + $i }
}
PS1
usb() { local w="$OUT/usb_list.ps1"; command -v cygpath >/dev/null 2>&1 && w=$(cygpath -w "$w")
  "$PS" -NoProfile -ExecutionPolicy Bypass -File "$w" > "$OUT/usb-$1.txt" 2>&1; say "USB ($1): $(head -1 "$OUT/usb-$1.txt")"; }

usb 0-przed
say "status z trybem serwisowym (Goggles Link, do kilku minut)"
(cd "$REL" && "$PS" -NoProfile -ExecutionPolicy Bypass -File analog_menu.ps1 status -Json) > "$OUT/status.txt" 2>&1
say "status: kod $?"
grep -Eq '"state": *"not_installed"' "$OUT/status.txt" || stop "status nie pokazuje not_installed. Wyślij $OUT/status.txt."
T0=$(date +%s)
say "adb jest. Odczyty (tylko czytanie)."
lost_early() { say "adb ZNIKNĄŁ już przy odczytach startowych ($1), po $(( $(date +%s) - T0 )) s"; sleep 5; usb 1-po; pack; exit 2; }
[ "$(ndev)" = 1 ] || lost_early "lista urządzeń"
TID=$(timeout 20 "$A" devices -l 2>/dev/null | tr -d '\r' | awk '/ device /{for(i=1;i<=NF;i++) if($i ~ /^transport_id:/){sub(/transport_id:/,"",$i); print $i}}')
[ -n "$TID" ] && [ "$(echo "$TID" | grep -c .)" = 1 ] || lost_early "transport"
timeout 20 "$A" devices -l 2>/dev/null | tr -d '\r' | awk 'NR>1 && NF{$1="<serial>"; print}' > "$OUT/devices-l.txt"
AT() { timeout "$1" "$A" -t "$TID" "${@:2}"; }
id=$(AT 20 shell getprop ro.product.device 2>&1 | tr -d '\r')
[ "$(ndev)" = 1 ] && ! echo "$id" | grep -qiE 'error|no devices|not found|closed' || lost_early "model"
[ "$id" = e3t_zv902 ] || stop "to nie są Goggles 3 (e3t_zv902): '$id'."
AT $((DUR+180)) logcat -b all -v time > "$OUT/logcat-stream.txt" 2>&1 &
LC=$!
trap 'kill "$LC" 2>/dev/null' EXIT INT TERM
rd() { say "czytam: $1"; AT 60 shell "$2" > "$OUT/$1.txt" 2>&1; }
rd a-start 'cat /proc/uptime; getenforce; id'
rd ps-start 'ps -A -o PID,PPID,USER,ETIME,NAME,ARGS 2>/dev/null || ps -A'
rd getprop-start 'getprop'
rd dmesg-start 'dmesg 2>&1 | tail -n 400'
rd logcat-dump-start 'logcat -b all -d -v time 2>&1 | tail -n 4000'
say "uptime gogli na starcie: $(head -1 "$OUT/a-start.txt" | tr -d '\r')"
lost=0; last=; pu=
while [ $(( $(date +%s) - T0 )) -lt "$DUR" ]; do
  r=$(AT 20 shell 'read u x < /proc/uptime; echo "$u usb=$(getprop sys.usb.config) state=$(getprop sys.usb.state) adbd=$(getprop init.svc.adbd)"' 2>&1 | tr -d '\r')
  if [ "$(ndev)" != 1 ] || [ -z "$r" ] || echo "$r" | grep -qiE 'no devices|not found|error|closed' || ! kill -0 "$LC" 2>/dev/null; then
    lost=1; say "adb ZNIKNĄŁ po $(( $(date +%s) - T0 )) s (ostatnio: $last)"; break
  fi
  u=${r%% *}
  if [ -n "$pu" ] && awk -v a="$u" -v b="$pu" 'BEGIN{exit !(a<b)}'; then
    lost=1; say "RESTART gogli (uptime $pu -> $u)"; break
  fi
  pu=$u
  last=$r; echo "$(date +%H:%M:%S) +$(( $(date +%s) - T0 ))s $r" >> "$OUT/poll.txt"
  sleep 3
done
if [ "$lost" = 0 ]; then
  say "adb przetrwał ${DUR}s. Ostatni odczyt."
  rd ps-end 'ps -A -o PID,PPID,USER,ETIME,NAME,ARGS 2>/dev/null || ps -A'
  rd dmesg-end 'dmesg 2>&1 | tail -n 400'
  say "Uwaga: ten skrypt nie powtarza odczytu plików z części 0, więc brak utraty tutaj nie wyklucza, że to on ją wywołał."
fi
kill "$LC" 2>/dev/null; for i in 1 2 3 4 5; do kill -0 "$LC" 2>/dev/null || break; sleep 1; done
kill -9 "$LC" 2>/dev/null; wait "$LC" 2>/dev/null
sleep 5; usb 1-po
say "linii logcat w strumieniu: $(grep -c '' "$OUT/logcat-stream.txt")"
say "GOTOWE. Nie wyłączaj jeszcze gogli. Napisz, czy gogle się zrestartowały (logo DJI) w trakcie."
pack
[ "$lost" = 1 ] && exit 2
exit 0
