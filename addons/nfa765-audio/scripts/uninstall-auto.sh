#!/bin/bash
set -euo pipefail
[[ $EUID -eq 0 ]] || { echo 'Stop automatic aptX as the normal user, then run with sudo.' >&2; exit 2; }
if pgrep -f '/Applications/NFA765 aptX Auto.app/Contents/MacOS/NfaAptxAuto' >/dev/null; then
  echo 'Stop automatic aptX first.' >&2; exit 2
fi
launchctl bootout system/org.nfa765.aptx.bridge 2>/dev/null || true
rm -f /Library/LaunchDaemons/org.nfa765.aptx.bridge.plist
base='/Library/Application Support/NFA765 aptX'
backup="$base/backups/auto-uninstalled-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$backup"
[[ ! -d '/Applications/NFA765 aptX Auto.app' ]] || mv '/Applications/NFA765 aptX Auto.app' "$backup/"
[[ ! -d "$base/runtime" ]] || mv "$base/runtime" "$backup/"
[[ ! -d "$base/bin" ]] || mv "$base/bin" "$backup/"
[[ ! -f "$base/auto-service.py" ]] || mv "$base/auto-service.py" "$backup/"
echo 'Automatic startup removed; native HAL and base 0.5 retained.'
