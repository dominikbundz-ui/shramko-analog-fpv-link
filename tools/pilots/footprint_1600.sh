#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# footprint_1600.sh - READ-ONLY footprint of DJI Goggles 3 (firmware 01.00.1600) for docs/pilots/TEST-1600-AB.md.
#
# It never writes on the goggles: every command it sends is a read (getprop, getenforce, id, find, stat,
# sha256sum, readlink, cat, grep, ps-like reads of /proc). It writes only on this PC, into FP_OUT.
#
#   bash tools/pilots/footprint_1600.sh [--dry-run] snap NAME          read the goggles into FP_OUT/NAME.txt
#   bash tools/pilots/footprint_1600.sh gate NAME                      may our test start? (Visor / tinkerglass found?)
#   bash tools/pilots/footprint_1600.sh compare BEFORE AFTER STEP      did only the expected things change?
#        STEP = none | bench | try | session | end | final            (see docs/pilots/TEST-1600-AB.md)
#
# snap refuses unless exactly one adb device is connected and its ro.product.device is exactly e3t_zv902.
# gate and compare read only the files in FP_OUT; they never call adb. --dry-run prints what snap would send.
# Exit codes: 0 = OK, 1 = STOP (a change or a finding that the test does not allow), 3 = refused / usage.
# Env: FP_ADB (adb program, default adb), FP_OUT (default ./fp-1600), FP_VISOR (extra regex for Visor's names,
#      case-insensitive; "visor" is always looked for), FP_CAP (largest file hashed, bytes, default 67108864).
set -u
export MSYS_NO_PATHCONV=1                  # Git Bash must not turn /vendor/... into a Windows path
ADB=${FP_ADB:-adb}
OUT=${FP_OUT:-./fp-1600}
CAP=${FP_CAP:-67108864}
VISOR_RE="visor${FP_VISOR:+|$FP_VISOR}"
DRY=0
[ "${1:-}" = --dry-run ] && { DRY=1; shift; }
CMD=${1:-}
usage() { sed -n '3,17p' "$0" | sed 's/^# \{0,1\}//'; exit 3; }
case "$CMD" in snap|gate|compare) ;; *) usage;; esac
case "$CAP" in ''|*[!0-9]*) echo "FP_CAP must be a number"; exit 3;; esac
name_ok() { case "$1" in ''|*[!A-Za-z0-9._-]*) return 1;; esac; return 0; }

# --------------------------------------------------------------------------------------------- the remote read
# One line for `adb shell` (every statement ends in ';'). R is empty on the goggles; the offline test sets it.
# Tags: ID uid | SE selinux | V prop | G region-like prop | X path absent/denied/error | D dir | F file | L link |
#       O other | T trigger file holds a tinkerglass start | M mount | P process name|exe | Q pid of a DJI service |
#       S library mapped into a DJI service (dji_glasses, dji_sdrs_agent, dji_sys: dji_sys loads gps.default.so) |
#       E LD_ variable of a DJI service | U usb bcdDevice
read -r -d '' REMOTE <<EOF
ulimit -c 0; R=; CAP=$CAP;
echo "ID|\$(id -u 2>&1)"; echo "SE|\$(getenforce 2>&1)";
for k in ro.product.device ro.dji.build.version ro.build.version.incremental ro.build.type; do echo "V|\$k|\$(getprop \$k)"; done;
getprop 2>/dev/null | grep -iE 'country|region|locale|area_code|sku' | sed 's/^/G|/';
for p in /vendor/tinkerglass /data/tinkerglass /data/vendor/tinkerglass /data/shramko-analog /cache/upgrade_test /vendor/lib64/gps.default.so /vendor/etc/init /data/local/tmp; do
  q="\$R\$p";
  if [ ! -e "\$q" ] && [ ! -L "\$q" ]; then
    if ls -d "\$q" 2>&1 | grep -qi denied; then echo "X|\$p|denied"; else echo "X|\$p|absent"; fi; continue;
  fi;
  find "\$q" -xdev 2>&1 | while IFS= read -r e; do
    case "\$e" in find:*) echo "X|\$p|error \$(echo "\$e" | tr '|' '/')"; continue;; esac;
    n=\${e#\$R};
    if [ -L "\$e" ]; then echo "L|\$n|\$(readlink "\$e")";
    elif [ -d "\$e" ]; then echo "D|\$n|\$(stat -c '%a %u:%g' "\$e" 2>&1)";
    elif [ -f "\$e" ]; then s=\$(stat -c %s "\$e" 2>&1);
      if [ "\$s" -le "\$CAP" ] 2>/dev/null; then h=\$(sha256sum "\$e" 2>&1 | cut -d' ' -f1); else h=big; fi;
      echo "F|\$n|\$s|\$(stat -c '%a %u:%g' "\$e" 2>&1)|\$h";
    else echo "O|\$n|\$(stat -c %F "\$e" 2>&1)"; fi;
  done;
done;
for t in upgrade_info UP_INFO_BLK_UP_TEST_SAVED_CMD; do f="\$R/cache/upgrade_test/\$t";
  if cat "\$f" > /dev/null 2>&1; then
    if grep -q -e /vendor/tinkerglass/boot.rc -e dji.tinkerglass.boot "\$f"; then echo "T|\$t|tinkerglass"; else echo "T|\$t|no"; fi;
  elif [ -e "\$f" ]; then echo "T|\$t|denied"; else echo "T|\$t|absent or denied"; fi;
done;
grep -E ' (/vendor|/vendor/tinkerglass|/data|/cache) ' /proc/mounts | sed 's/^/M|/';
for d in /proc/[0-9]*; do x=\$(readlink \$d/exe 2>/dev/null); [ -n "\$x" ] || continue;
  c=\$(cat \$d/comm 2>/dev/null); echo "P|\$c|\$x";
  case "\$c" in dji_glasses|dji_sdrs_agent|dji_sys)
    echo "Q|\$c|\${d#/proc/}";
    grep -o '/[^ ]*[.]so[^ ]*' \$d/maps 2>/dev/null | sort -u | sed "s#^#S|\$c|#";
    tr '\\0' '\\n' < \$d/environ 2>/dev/null | grep '^LD_' | sed "s#^#E|\$c|#";;
  esac;
done;
for f in /config/usb_gadget/*/bcdDevice /sys/kernel/config/usb_gadget/*/bcdDevice; do [ -f "\$f" ] && echo "U|\$f|\$(cat "\$f" 2>&1)"; done;
echo "END|ok";
EOF
REMOTE_LINE=$(printf '%s' "$REMOTE" | tr '\n' ' ')

say() { echo "$*"; }
stop() { echo "STOP: $*"; exit 1; }

snap() {
  local name=$1 n prod f
  name_ok "$name" || { echo "NAME: letters, digits, . _ - only"; exit 3; }
  f="$OUT/$name.txt"
  if [ "$DRY" = 1 ]; then
    say "[dry-run] nothing is sent to the goggles. snap would run, in this order:"
    say "  $ADB devices                                   (exactly one line ending in 'device', else refuse)"
    say "  $ADB shell getprop ro.product.device            (exactly e3t_zv902, else refuse)"
    say "  $ADB shell '<read-only script below>'          -> $f"
    say "----- read-only script (one line on the wire) -----"
    printf '%s\n' "$REMOTE"
    exit 0
  fi
  [ -e "$f" ] && { echo "refused: $f exists already (pick a new NAME, nothing is overwritten)"; exit 3; }
  "$ADB" version > /dev/null 2>&1 || { echo "refused: adb not found (set FP_ADB)"; exit 3; }
  n=$("$ADB" devices | tr -d '\r' | grep -c "$(printf '\t')device$")
  [ "$n" = 1 ] || { echo "refused: $n adb devices in state 'device' (exactly one: the Goggles 3)"; exit 3; }
  prod=$("$ADB" shell getprop ro.product.device | tr -d '\r')
  [ "$prod" = e3t_zv902 ] || { echo "refused: the adb device is '$prod', not exactly e3t_zv902 (DJI Goggles 3)"; exit 3; }
  mkdir -p "$OUT" || exit 3
  {
    echo "# footprint_1600 snap $name $(date '+%F %T')"
    echo "A|devices|$n"
    echo "A|state|$("$ADB" get-state 2>&1 | tr -d '\r')"
    "$ADB" shell "$REMOTE_LINE" | tr -d '\r' | LC_ALL=C sort -u
  } > "$f.part" || { rm -f "$f.part"; echo "refused: the read failed"; exit 3; }
  grep -q '^END|ok$' "$f.part" || { echo "refused: the read did not finish (see $f.part)"; exit 3; }
  mv "$f.part" "$f"
  say "snapshot: $f ($(grep -c '' "$f") lines; SELinux $(sed -n 's/^SE|//p' "$f"))"
}

body() { grep -v -e '^#' -e '^END|' "$1" | LC_ALL=C sort -u; }

gate() {
  local f="$OUT/$1.txt" hits=0
  [ -f "$f" ] || { echo "no snapshot $f"; exit 3; }
  hit() { echo "  - $*"; hits=$((hits + 1)); }
  echo "gate $1:"
  grep -q '^ID|0$' "$f" || hit "the adb shell is not root ($(sed -n 's/^ID|//p' "$f")): the test needs the service-mode root shell"
  grep -q '^V|ro.product.device|e3t_zv902$' "$f" || hit "not e3t_zv902"
  grep -q '^V|ro.build.version.incremental|38460$' "$f" || hit "firmware build is not 38460 (01.00.1600)"
  grep -q '^SE|Enforcing$' "$f" || hit "SELinux is '$(sed -n 's/^SE|//p' "$f")', not Enforcing: something already changed it (Visor? an earlier try?) - power off and on first"
  grep -E '^[DFLO]\|/(vendor|data|data/vendor)/tinkerglass(/|\|)' "$f" | head -3 | while IFS= read -r l; do echo "  - tinkerglass present: $l"; done
  grep -qE '^[DFLO]\|/(vendor|data|data/vendor)/tinkerglass(/|\|)' "$f" && hits=$((hits + 1))
  grep -q '^T|[^|]*|tinkerglass$' "$f" && hit "a start file in /cache/upgrade_test holds a tinkerglass start"
  grep -qiE '^U\|[^|]*\|0x0?540$' "$f" && hit "USB bcdDevice 0x0540: tinkerglass' USB mode is on"
  grep -iE "$VISOR_RE" "$f" | grep -v '^#' | head -5 | while IFS= read -r l; do echo "  - name like Visor: $l"; done
  grep -v '^#' "$f" | grep -qiE "$VISOR_RE" && hits=$((hits + 1))
  # programs that do not run from the firmware's own folders, and foreign code inside DJI's screen / radio service
  awk -F'|' '$1 == "P" && $3 !~ /^\/(system|system_ext|vendor|apex|product|odm)\// && $3 != "/init" { print }' "$f" |
    head -8 | while IFS= read -r l; do echo "  - program outside the firmware folders: $l"; done
  awk -F'|' '$1 == "P" && ($3 !~ /^\/(system|system_ext|vendor|apex|product|odm)\// && $3 != "/init" || $3 ~ /tinkerglass|deleted/) { n++ } END { exit !n }' "$f" &&
    hits=$((hits + 1))
  awk -F'|' '$1 == "S" && $3 !~ /^\/(system|system_ext|apex)\// && $3 !~ /^\/vendor\/lib/ { print }' "$f" |
    head -5 | while IFS= read -r l; do echo "  - foreign library in a DJI service: $l"; done
  awk -F'|' '$1 == "S" && ($3 !~ /^\/(system|system_ext|apex)\// && $3 !~ /^\/vendor\/lib/) { n++ } END { exit !n }' "$f" &&
    hits=$((hits + 1))
  grep -q '^E|' "$f" && hit "LD_ variables in a DJI service: $(grep '^E|' "$f" | head -2 | tr '\n' ' ')"
  grep -q '^F|/data/local/tmp/odji/nb_' "$f" && hit "files nb_* already in /data/local/tmp/odji (not ours from this run)"
  grep -q '^Q|dji_glasses|' "$f" || hit "dji_glasses is not running"
  # gps.default.so is loaded by dji_sys and is a known place for a closed mod's loader: we have no stock hash for 1600,
  # so this is never an OK by itself: print it for a by-hand comparison. dji_sys libraries outside /system and
  # /vendor/lib* already stop above; one hidden inside /vendor/lib64 is not seen by this gate.
  echo "  (check by hand) gps.default.so: $(grep '^F|/vendor/lib64/gps.default.so|' "$f" | cut -d'|' -f3,5)"
  grep -q '^Q|dji_sys|' "$f" || echo "  (note) dji_sys not seen: its libraries were not checked"
  if [ "$hits" = 0 ]; then echo "GATE: OK (no tinkerglass and nothing of the patterns found; this does NOT prove Visor is inactive)"; return 0; fi
  echo "GATE: STOP ($hits finding(s)). Do not run try or the bench. See docs/pilots/TEST-1600-AB.md, part 0."
  return 1
}

# lines that may change in a step (regex on the line without its +/- sign)
allowed_for() {
  local TGP='(tgd|tg-usbd|tinkerglass_[a-z_]*|channels|quickbar|analog_view|network|pcdisplay_bridg|screencast_brid|runcon)'
  case "$1" in
    none)    echo '^$';;
    bench)   echo '^(X\|/data/local/tmp/odji\|absent|D\|/data/local/tmp/odji\|.*|P\|nb_daemon_[a-z]*\|.*)$';;
    try)     echo "^([DFLOX]\\|/(vendor|data)/tinkerglass(/|\\|).*|SE\\|.*|M\\|.*|Q\\|.*|P\\|$TGP\\|.*|P\\|[^|]*\\|/(vendor|data)/tinkerglass/.*|S\\|[^|]*\\|/vendor/tinkerglass/.*|E\\|.*tinkerglass.*)\$";;
    session) echo "^([DFLOX]\\|/data/tinkerglass(/|\\|).*|P\\|$TGP\\|.*|P\\|[^|]*\\|/vendor/tinkerglass/.*)\$";;
    end)     echo "^([DFLOX]\\|/(vendor|data)/tinkerglass(/|\\|).*|[DFLOX]\\|/data/shramko-analog(/|\\|).*|M\\|.*|Q\\|.*|P\\|$TGP\\|.*|P\\|[^|]*\\|/(vendor|data)/tinkerglass/.*|P\\|[^|]*\\|/data/shramko-analog/.*|S\\|[^|]*\\|/vendor/tinkerglass/.*|E\\|.*tinkerglass.*)\$";;
    final)   echo '^(X\|/vendor/tinkerglass\|absent|D\|/vendor/tinkerglass\|.*|X\|/data/shramko-analog\|absent|D\|/data/shramko-analog(/backup)?\|.*|X\|/data/local/tmp/odji\|absent|D\|/data/local/tmp/odji\|.*|Q\|.*)$';;
    *) return 1;;
  esac
}
# short-lived programs of the read itself (and of adb) that may come or go in any step
NOISE='^P\|(sh|ps|find|sha256sum|stat|cat|grep|sort|readlink|toybox|sleep|getprop|getenforce|sed|cut|tr|ls|id|logcat|timeout|adbd)\|'

compare() {
  local a="$OUT/$1.txt" b="$OUT/$2.txt" step=$3 re bad=0 ta tb d
  [ -f "$a" ] && [ -f "$b" ] || { echo "need $a and $b"; exit 3; }
  re=$(allowed_for "$step") || { echo "STEP must be none|bench|try|session|end|final"; exit 3; }
  ta=$(mktemp); tb=$(mktemp); d=$(mktemp)
  body "$a" > "$ta"; body "$b" > "$tb"
  { LC_ALL=C comm -23 "$ta" "$tb" | sed 's/^/-/'; LC_ALL=C comm -13 "$ta" "$tb" | sed 's/^/+/'; } > "$d"
  echo "compare $1 -> $2, step $step: $(grep -c '' "$d") changed line(s)"
  # /cache/upgrade_test closed under Enforcing and open under Permissive: that is a change of what can be read
  local cache_was_closed=0
  grep -qE '^X\|/cache/upgrade_test\|(denied|error)|^T\|[^|]*\|denied$' "$ta" && cache_was_closed=1
  while IFS= read -r l; do
    s=${l:0:1}; x=${l:1}
    if [[ $x =~ ^T\|[^|]*\|tinkerglass$ ]]; then echo "  STOP  $l   (a tinkerglass start in /cache/upgrade_test)"; bad=$((bad + 1)); continue; fi
    if [[ $x =~ $NOISE ]] || [[ $x =~ $re ]]; then echo "  ok    $l"; continue; fi
    if [ "$cache_was_closed" = 1 ] && [[ $x =~ ^([DFX]\|/cache/upgrade_test|T\|) ]]; then
      echo "  note  $l   (this folder could not be read before; now it can: new baseline, not a change of content)"; continue
    fi
    echo "  STOP  $l"; bad=$((bad + 1))
  done < "$d"
  rm -f "$ta" "$tb" "$d"
  if [ "$bad" = 0 ]; then echo "RESULT: OK (only what step '$step' may change)"; return 0; fi
  echo "RESULT: STOP: $bad change(s) that step '$step' does not make."
  echo "  A program line (P|...) can blink: take one more snapshot and compare again. Anything else: stop the test,"
  echo "  do not run end or any other step, switch the goggles off, and send both snapshots (docs/pilots/TEST-1600-AB.md, part C)."
  return 1
}

case "$CMD" in
  snap) [ $# -eq 2 ] || usage; snap "$2";;
  gate) [ $# -eq 2 ] || usage; name_ok "$2" || usage; gate "$2";;
  compare) [ $# -eq 4 ] || usage; name_ok "$2" && name_ok "$3" || usage; compare "$2" "$3" "$4";;
esac
