#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# part0_1600.sh - part 0 of docs/pilots/TEST-1600-AB.md in one go, for a pilot with Visor installed.
#
#   bash tools/pilots/part0_1600.sh <folder of the unzipped release, the one with analog_menu.ps1>
#
# READ-ONLY on the goggles. It runs only:
#   - the release's own `analog_menu.ps1 status -Json` (read-only; it turns on the goggles' service mode (adb)
#     until power-off, nothing on their disk), and
#   - tools/pilots/footprint_1600.sh snap / compare / gate (reads only; compare and gate never call adb).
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

status() {   # $1: label. Read-only. Requires state not_installed.
  local out="$FP_OUT/status-$1.txt"
  say ""; say "== analog_menu.ps1 status ($1)"
  (cd "$REL" && "$PS" -NoProfile -ExecutionPolicy Bypass -File analog_menu.ps1 status -Json) > "$out" 2>&1
  local rc=$?
  tee -a "$LOG" < "$out"
  grep -Eq '"state": *"not_installed"' "$out" || stop "status nie pokazuje not_installed (kod $rc). Wyślij $out."
  say "status: not_installed (OK)"
}
snap() { say ""; say "== odczyt $1"; bash "$FP" snap "$1" 2>&1 | tee -a "$LOG"; [ "${PIPESTATUS[0]}" = 0 ] || stop "odczyt $1 się nie udał."; }
info() { say ""; say "== $*"; bash "$FP" "$@" 2>&1 | tee -a "$LOG"; return 0; }   # compare / gate: result only recorded

say "part0_1600.sh $(date '+%Y-%m-%d %H:%M:%S')   release: $REL   wyniki: $FP_OUT"
say ""; say "== sumy kontrolne wydania (tylko na tym komputerze)"
(cd "$REL" && sha256sum -c --quiet SHA256SUMS.txt) 2>&1 | tee -a "$LOG"
[ "${PIPESTATUS[0]}" = 0 ] || stop "pliki wydania nie zgadzają się z SHA256SUMS.txt."
say "sumy wydania: OK"
if tasklist 2>/dev/null | grep -qi 'DJI Assistant'; then stop "DJI Assistant 2 działa. Zamknij go i uruchom skrypt jeszcze raz."; fi
bash "$FP" --dry-run snap probny > "$FP_OUT/dry-run.txt" 2>&1
say "podgląd odczytu (nic nie wysłane do gogli): $FP_OUT/dry-run.txt"

say ""; say "KROK 1: wtyczka Visora WŁĄCZONA (tak jak zwykle)."
enter "Gogle włączone, tryb cyfrowy (O4), odczekaj minutę po starcie, gogle podłączone USB. Nie włączaj trybu analogowego."
status 1
snap 01-plugin-on

say ""; say "KROK 2: wtyczka Visora WYŁĄCZONA."
ask "Którym ruchem joysticka otwiera się menu Visora (lewo/prawo/inny)?"
enter "Wyłącz w menu Visora wtyczkę Analog VRX (nic innego nie zmieniaj). Zostań w trybie cyfrowym."
ask "Jak nazywają się pozycje w menu, które wybrałeś?"
snap 02-plugin-off

say ""; say "KROK 3: po restarcie, wtyczka nadal wyłączona."
enter "Wyłącz gogle, włącz je, tryb cyfrowy, odczekaj minutę. Podłącz USB."
ask "Czy w Status > Switch jest pozycja Analog (t/n)? (Nie wybieraj jej.)"
status 2
snap 03-po-restarcie
snap 00-start
snap 00-start-2

say ""; say "== wyniki porównań (STOP przy plugin-on/off/restart jest tu normalny: to są różnice, których szukamy)"
info compare 00-start 00-start-2 none
info gate 00-start
info compare 01-plugin-on 02-plugin-off none
info compare 02-plugin-off 03-po-restarcie none

PACK="$(dirname "$FP_OUT")/wyniki-part0-$(date +%Y%m%d-%H%M).tar"
tar -cf "$PACK" -C "$(dirname "$FP_OUT")" "$(basename "$FP_OUT")" || stop "nie udało się spakować wyników."
say ""; say "GOTOWE. Wyłącz gogle (adb zniknie). Jeżeli chcesz dalej latać na Visorze, włącz z powrotem wtyczkę w jego menu."
say "Wyślij plik: $PACK"
exit 0
