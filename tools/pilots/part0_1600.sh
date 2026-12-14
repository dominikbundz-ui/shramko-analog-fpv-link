#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# part0_1600.sh - part 0 of docs/pilots/TEST-1600-AB.md in one go, for a pilot with Visor installed.
#
#   bash tools/pilots/part0_1600.sh <folder of the unzipped release, the one with analog_menu.ps1>
#
# READ-ONLY on the goggles. It runs only:
#   - the release's own `analog_menu.ps1 status -Json -NoServiceMode` (reads over adb if adb already sees the
#     goggles; it never starts Shramko Goggles Link and sends nothing when adb sees nothing),
#   - a Windows device list of the DJI USB device (VID 2CA3): names, driver, hardware IDs; no serials, no writes, and
#   - tools/pilots/footprint_1600.sh snap / compare / gate, only when adb sees the goggles (reads only).
# Goggles Link service mode (DUML 0x64) is NOT used by default: on goggles with Visor installed its effect on Visor is
# unknown (Goggles Link has no Visor guard). FP_SERVICE_MODE=1 lets `status` start an accepted Goggles Link
# installer from Downloads: only after the pilot read and accepted that in docs/pilots/TEST-1600-AB.md 0.3.
# Without adb the script runs in USB-only mode: Windows device lists at each step, nothing sent to the goggles.
# It never runs try, install, end, remove or any other verb. It writes only on this PC: FP_OUT and one .tar.
# The pilot does the goggles' part (Visor plugin on/off, restart) when the script asks and presses Enter.
# Exit codes: 0 = done (results packed), 1 = stopped (see the message), 3 = refused / usage.
set -u
export MSYS_NO_PATHCONV=1
HERE=$(cd "$(dirname "$0")" && pwd)
FP="$HERE/footprint_1600.sh"
REL=${1:-}
[ -n "$REL" ] && [ -f "$REL/analog_menu.ps1" ] && [ -f "$REL/SHA256SUMS.txt" ] || {
  echo "Użycie: bash tools/pilots/part0_1600.sh <folder rozpakowanego v0.5.3 z analog_menu.ps1>"
  [ -n "$REL" ] && echo "W '$REL' nie ma analog_menu.ps1 i SHA256SUMS.txt."
  echo "Pliki analog_menu.ps1 na dysku C: (Pobrane i Pulpit):"
  ls -d /c/Users/*/Downloads/*/v0.5.3 /c/Users/*/Downloads/*/*/v0.5.3 /c/Users/*/Desktop/*/v0.5.3 2>/dev/null || echo "  (nie znaleziono: rozpakuj analog-v0.5.3-alpha.zip)"
  exit 3; }
REL=$(cd "$REL" && pwd)
[ -f "$FP" ] || { echo "Brak $FP"; exit 3; }
export FP_OUT=${FP_OUT:-$HOME/test1600/part0-$(date +%Y%m%d-%H%M%S)}   # a new folder each run: snap never overwrites
if [ -z "${FP_ADB:-}" ]; then
  if command -v cygpath >/dev/null 2>&1 && [ -n "${LOCALAPPDATA:-}" ]; then
    FP_ADB="$(cygpath -u "$LOCALAPPDATA")/ShramkoAnalogFPVLink/tools/adb/platform-tools/adb.exe"
  else
    FP_ADB=adb
  fi
fi
export FP_ADB
PS=${FP_POWERSHELL:-}
if [ -z "$PS" ]; then
  if command -v powershell.exe >/dev/null 2>&1; then PS=powershell.exe
  else PS=/c/Windows/System32/WindowsPowerShell/v1.0/powershell.exe; fi   # MSYS2 shells do not inherit PATH
fi
[ -e "$FP_OUT" ] && [ -n "$(ls -A "$FP_OUT" 2>/dev/null)" ] && { echo "Folder $FP_OUT nie jest pusty: podaj nowy FP_OUT."; exit 3; }
mkdir -p "$FP_OUT" || exit 3
LOG="$FP_OUT/part0-log.txt"
NOTES="$FP_OUT/notatki.txt"
: > "$NOTES"
say() { echo "$*" | tee -a "$LOG"; }
stop() { say ""; say "STOP: $*"; say "Nic więcej nie uruchamiaj. Wyłącz gogle i wyślij folder $FP_OUT."; exit 1; }
enter() { echo; read -r -p ">>> $* Potem naciśnij Enter. " _; echo "[pilot] $*" >> "$LOG"; }
ask() { local a; read -r -p ">>> $1 " a; echo "$1 $a" >> "$NOTES"; echo "[pilot] $1 $a" >> "$LOG"; }

MODE=adb    # adb: status + snaps; usb: no adb (service mode off), Windows device lists only
HAD_ADB=0   # 1 once a status saw the goggles over adb
status() {   # $1: label. Read-only. Requires state not_installed; without adb (and service mode off) -> MODE=usb.
  local out="$FP_OUT/status-$1.txt"
  say ""; say "== analog_menu.ps1 status ($1)"
  if [ "${FP_SERVICE_MODE:-0}" = 1 ]; then
    (cd "$REL" && "$PS" -NoProfile -ExecutionPolicy Bypass -File analog_menu.ps1 status -Json) > "$out" 2>&1
  else
    (cd "$REL" && "$PS" -NoProfile -ExecutionPolicy Bypass -File analog_menu.ps1 status -Json -NoServiceMode) > "$out" 2>&1
  fi
  local rc=$?
  tee -a "$LOG" < "$out"
  if grep -Eq '"state": *"not_installed"' "$out"; then
    [ "$MODE" = usb ] && stop "adb pojawił się dopiero teraz ($1). Wyślij $FP_OUT."
    HAD_ADB=1
    say "status: not_installed (OK)"; return 0
  fi
  if [ "${FP_SERVICE_MODE:-0}" != 1 ] && grep -Eq '"code": *"needs_service_mode"' "$out" && [ "$rc" = 3 ]; then
    [ "$HAD_ADB" = 1 ] && say "UWAGA: adb był przy wcześniejszym statusie, teraz ($1) go nie ma. Zapisz to w notatkach."
    MODE=usb
    say "status: adb nie widzi gogli, a tryb serwisowy jest wyłączony (tak ma być przy Visorze)."
    say "Dalej tylko odczyt USB po stronie Windows: do gogli nic nie jest wysyłane."
    return 0
  fi
  stop "status nie pokazuje not_installed (kod $rc). Wyślij $out."
}
snap() { [ "$MODE" = adb ] || return 0; say ""; say "== odczyt $1"; bash "$FP" snap "$1" 2>&1 | tee -a "$LOG"; [ "${PIPESTATUS[0]}" = 0 ] || stop "odczyt $1 się nie udał."; }
USBPS="$FP_OUT/usb_list.ps1"
usbsnap() {  # $1: label. Windows-only read: DJI (VID 2CA3) devices, driver, hardware IDs. No instance IDs (serials).
  local out="$FP_OUT/usb-$1.txt" w n=0
  w=$USBPS; command -v cygpath >/dev/null 2>&1 && w=$(cygpath -w "$USBPS")
  while :; do
    say ""; say "== USB w Windows ($1), tylko odczyt"
    "$PS" -NoProfile -ExecutionPolicy Bypass -File "$w" > "$out" 2>&1
    tee -a "$LOG" < "$out"
    grep -q '^ERROR' "$out" && stop "lista urządzeń w Windows się nie udała. Wyślij $out."
    grep -q 'VID_2CA3' "$out" && return 0
    n=$((n+1)); [ "$n" -ge 3 ] && stop "Windows nie widzi gogli DJI ($1)."
    enter "Windows nie widzi gogli DJI. Wyłącz gogle, podłącz kabel do portu w komputerze, włącz gogle, odczekaj minutę."
  done
}
info() { say ""; say "== $*"; bash "$FP" "$@" 2>&1 | tee -a "$LOG"; return 0; }   # compare / gate: result only recorded

say "part0_1600.sh $(date '+%Y-%m-%d %H:%M:%S')   release: $REL   wyniki: $FP_OUT"
say ""; say "== sumy kontrolne wydania (tylko na tym komputerze)"
(cd "$REL" && sha256sum -c --quiet SHA256SUMS.txt) 2>&1 | tee -a "$LOG"
[ "${PIPESTATUS[0]}" = 0 ] || stop "pliki wydania nie zgadzają się z SHA256SUMS.txt."
say "sumy wydania: OK"
if tasklist 2>/dev/null | grep -qi 'DJI Assistant'; then stop "DJI Assistant 2 działa. Zamknij go i uruchom skrypt jeszcze raz."; fi
bash "$FP" --dry-run snap probny > "$FP_OUT/dry-run.txt" 2>&1
say "podgląd odczytu (nic nie wysłane do gogli): $FP_OUT/dry-run.txt"
cat > "$USBPS" <<'PS1'
# Read-only: list present DJI USB devices (VID 2CA3). Prints no instance ID (it holds the serial number), and
# names are redacted: a driverless node can be named after the USB product string 'Goggles3-<serial>'.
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
if [ "${FP_SERVICE_MODE:-0}" = 1 ]; then
  say "UWAGA: FP_SERVICE_MODE=1: status może uruchomić Shramko Goggles Link (tryb serwisowy do wyłączenia gogli)."
else
  say "Tryb serwisowy (Goggles Link): WYŁĄCZONY. Skrypt nic nie wysyła do gogli, gdy adb ich nie widzi."
fi

say ""; say "KROK 1: wtyczka Visora WŁĄCZONA (tak jak zwykle)."
enter "Gogle włączone, tryb cyfrowy (O4), odczekaj minutę po starcie, gogle podłączone USB. Nie włączaj trybu analogowego."
usbsnap 01-plugin-on
status 1
snap 01-plugin-on

say ""; say "KROK 2: wtyczka Visora WYŁĄCZONA."
ask "Którym ruchem joysticka otwiera się menu Visora (lewo/prawo/inny)?"
enter "Wyłącz w menu Visora wtyczkę Analog VRX (nic innego nie zmieniaj). Zostań w trybie cyfrowym."
ask "Jak nazywają się pozycje w menu, które wybrałeś?"
usbsnap 02-plugin-off
snap 02-plugin-off

say ""; say "KROK 3: po restarcie, wtyczka nadal wyłączona."
enter "Wyłącz gogle, włącz je, tryb cyfrowy, odczekaj minutę. Podłącz USB."
ask "Czy w Status > Switch jest pozycja Analog (t/n)? (Nie wybieraj jej.)"
usbsnap 03-po-restarcie
status 2
snap 03-po-restarcie
snap 00-start
snap 00-start-2

say ""; say "== USB: różnice między stanami (puste = bez zmian)"
diff "$FP_OUT/usb-01-plugin-on.txt" "$FP_OUT/usb-02-plugin-off.txt" 2>&1 | tee -a "$LOG" "$FP_OUT/usb-diff-on-off.txt" >/dev/null
diff "$FP_OUT/usb-02-plugin-off.txt" "$FP_OUT/usb-03-po-restarcie.txt" 2>&1 | tee -a "$LOG" "$FP_OUT/usb-diff-off-restart.txt" >/dev/null
cat "$FP_OUT/usb-diff-on-off.txt" "$FP_OUT/usb-diff-off-restart.txt"
if [ "$MODE" = usb ] && [ "$HAD_ADB" = 1 ] && [ -f "$FP_OUT/01-plugin-on.txt" ] && [ -f "$FP_OUT/02-plugin-off.txt" ]; then
  say ""; say "adb zniknął po restarcie: porównuję tylko odczyty sprzed restartu."
  info compare 01-plugin-on 02-plugin-off none
elif [ "$MODE" = adb ]; then
  say ""; say "== wyniki porównań (STOP przy plugin-on/off/restart jest tu normalny: to są różnice, których szukamy)"
  info compare 00-start 00-start-2 none
  info gate 00-start
  info compare 01-plugin-on 02-plugin-off none
  info compare 02-plugin-off 03-po-restarcie none
else
  say ""; say "Tryb tylko-USB: bez adb nie ma odczytów z gogli (snap/compare/gate pominięte)."
fi

PACK="$(dirname "$FP_OUT")/wyniki-part0-$(date +%Y%m%d-%H%M).tar"
tar -cf "$PACK" -C "$(dirname "$FP_OUT")" "$(basename "$FP_OUT")" || stop "nie udało się spakować wyników."
[ "$HAD_ADB" = 1 ] && [ "${FP_SERVICE_MODE:-0}" != 1 ] && say "adb był włączony bez naszego trybu serwisowego: zapisz w raporcie, skąd się wziął."
say ""; say "GOTOWE. Wyłącz gogle$([ "$MODE" = adb ] && [ "${FP_SERVICE_MODE:-0}" = 1 ] && echo " (adb zniknie)"). Jeżeli chcesz dalej latać na Visorze, włącz z powrotem wtyczkę w jego menu."
say "Wyślij plik: $PACK"
exit 0
