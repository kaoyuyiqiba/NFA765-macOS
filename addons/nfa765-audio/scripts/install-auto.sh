#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $EUID -eq 0 && $# -eq 1 ]] || { echo 'Run with sudo and the target username.' >&2; exit 2; }
if pgrep -f '/Applications/NFA765 aptX Auto.app/Contents/MacOS/NfaAptxAuto' >/dev/null; then
  echo 'Stop automatic aptX before updating its runtime.' >&2; exit 2
fi
user_name=$1
user_uid=$(id -u "$user_name")
[[ $user_uid -ge 500 ]] || exit 2
base='/Library/Application Support/NFA765 aptX'
app='/Applications/NFA765 aptX Auto.app'
# Root executes only its own small, immutable setup binary at boot.
install -d -m 755 -o root -g wheel "$base/bin"
install -m 644 -o root -g wheel scripts/auto-service.py "$base/auto-service.py"
install -m 755 -o root -g wheel build/bridge_setup "$base/bin/bridge_setup"
install -d -m 755 -o root -g wheel "$base/runtime/build" "$base/runtime/scripts"
install -m 644 -o root -g wheel scripts/start-aptx.py "$base/runtime/scripts/start-aptx.py"
install -m 755 -o root -g wheel build/classic_channel_probe build/audio_output build/native_ui build/native_connect build/native_disconnect build/libfreeaptx.dylib "$base/runtime/build/"
codesign --verify --deep --strict 'build/NFA765 aptX Auto.app'
# Keep the existing signed wrapper byte-for-byte if only runtime changed.
if [[ ! -d "$app" ]] || ! cmp -s 'build/NFA765 aptX Auto.app/Contents/MacOS/NfaAptxAuto' "$app/Contents/MacOS/NfaAptxAuto"; then
  if [[ -d "$app" ]]; then
    backup="$base/backups/auto-$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$backup"
    mv "$app" "$backup/"
  fi
  ditto 'build/NFA765 aptX Auto.app' "$app"
  chown -R root:wheel "$app"
  chmod -R go-w "$app"
fi
/usr/bin/python3 - "$user_uid" <<'PY'
import plistlib,sys
from pathlib import Path
p=Path('/Library/LaunchDaemons/org.nfa765.aptx.bridge.plist')
p.write_bytes(plistlib.dumps(dict(Label='org.nfa765.aptx.bridge',
    ProgramArguments=['/Library/Application Support/NFA765 aptX/bin/bridge_setup',sys.argv[1]],
    RunAtLoad=True,KeepAlive=dict(SuccessfulExit=False),ThrottleInterval=30,
    StandardOutPath='/var/log/nfa765-aptx-bridge.log',StandardErrorPath='/var/log/nfa765-aptx-bridge.log')))
PY
chown root:wheel /Library/LaunchDaemons/org.nfa765.aptx.bridge.plist
chmod 644 /Library/LaunchDaemons/org.nfa765.aptx.bridge.plist
"$base/bin/bridge_setup" "$user_uid"
launchctl bootout system/org.nfa765.aptx.bridge 2>/dev/null || true
launchctl bootstrap system /Library/LaunchDaemons/org.nfa765.aptx.bridge.plist
printf 'Boot initialization and aptX background application installed for %s.\n' "$user_name"
