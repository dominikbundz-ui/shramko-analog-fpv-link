#!/bin/bash
# SessionStart hook: install the Python third-party packages the pre-PR checks need
#   (security/scan_contribution.py, pytest tests, tools/recon/goggles_recon.py --dry-run),
# so a fresh Claude Code cloud container can run them. The repo ships no dependency manifest,
# so the list lives here; this script is the file that decides what gets installed.
set -euo pipefail

# Only act in Claude Code cloud sessions. Locally (e.g. on the pilot's Windows PC) do nothing.
if [ "${CLAUDE_CODE_REMOTE:-}" != "true" ]; then
  exit 0
fi

cd "${CLAUDE_PROJECT_DIR:-.}"

# Third-party imports used by the sanctioned checks and the test suite:
#   numpy (demod / fm_ntsc), pytest (tests), Pillow=PIL (gallery), cryptography (signature guard),
#   pyusb=usb (device/recon tooling). No apt packages or global tools are required.
PKGS="numpy pytest Pillow cryptography pyusb"

# pip installs into the system Python, a directory outside the checkout. Guard that install with a
# hash of THIS script, kept in that Python's package dir, so it re-runs when the list changes or when
# a rebuilt container kept the checkout but lost the packages.
purelib="$(python3 -I -c 'import sysconfig; print(sysconfig.get_path("purelib"))')"
hashes="$purelib/.session-start.sha256"
if ! sha256sum --check --status "$hashes" 2>/dev/null; then
  rm -f "$hashes"   # drop stale hashes first, so a failed install is retried next session
  log="$(mktemp)"
  if python3 -m pip install $PKGS > "$log" 2>&1; then
    sha256sum .claude/hooks/session-start.sh > "$hashes" || rm -f "$hashes"
    echo "session-start: installed/verified: $PKGS"
  else
    echo "session-start: pip install FAILED (deps may be missing): $PKGS"
    tail -20 "$log" >&2
    rm -f "$log"
    exit 1
  fi
  rm -f "$log"
else
  echo "session-start: Python deps already present ($PKGS)"
fi
