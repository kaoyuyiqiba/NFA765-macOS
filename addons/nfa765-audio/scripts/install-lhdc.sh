#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $EUID -eq 0 && $# -eq 1 ]] || { echo 'Run with sudo and the target username.' >&2; exit 2; }
if pgrep -f '/Applications/NFA765 aptX Auto.app/Contents/MacOS/NfaAptxAuto' >/dev/null; then
  echo 'Stop the automatic service before updating its backend.' >&2; exit 2
fi
user_uid=$(id -u "$1")
[[ $user_uid -ge 500 ]] || exit 2
base='/Library/Application Support/NFA765 aptX'
lhdc_base='/Library/Application Support/NFA765 LHDC'
backup="$base/backups/lhdc-$(date +%Y%m%d-%H%M%S)"
[[ -f "$base/runtime/scripts/start-aptx.py" ]] || { echo 'Install working aptX automatic service first.' >&2; exit 2; }
codesign --verify --strict build/NfaLhdc.driver
install -d -m 755 -o root -g wheel "$backup" "$lhdc_base/bin"
ditto "$base/runtime" "$backup/runtime"
ditto "$base/auto-service.py" "$backup/auto-service.py"
target=/Library/Audio/Plug-Ins/HAL/NfaLhdc.driver
if [[ -e "$target" ]]; then mv "$target" "$backup/NfaLhdc.driver"; fi
ditto build/NfaLhdc.driver "$target"
chown -R root:wheel "$target"
chmod -R go-w "$target"
install -m 755 -o root -g wheel build/lhdc_channel_probe "$base/runtime/build/"
install -m 644 -o root -g wheel scripts/start-aptx.py "$base/runtime/scripts/"
install -m 644 -o root -g wheel scripts/auto-service.py "$base/auto-service.py"
install -m 644 -o root -g wheel scripts/select-codec.py "$base/select-codec.py"
install -m 755 -o root -g wheel build/lhdc_bridge_setup "$lhdc_base/bin/"
# The previously authorized signed launcher stays byte-for-byte unchanged.
/usr/bin/python3 - "$user_uid" "$base/runtime" <<'PY'
import json,plistlib,sys
from pathlib import Path
(Path(sys.argv[2])/'codec-preference.json').write_text(json.dumps(dict(codec='lhdc'))+'\n')
p=Path('/Library/LaunchDaemons/org.nfa765.lhdc.bridge.plist')
p.write_bytes(plistlib.dumps(dict(Label='org.nfa765.lhdc.bridge',
    ProgramArguments=['/Library/Application Support/NFA765 LHDC/bin/lhdc_bridge_setup',sys.argv[1]],
    RunAtLoad=True,KeepAlive=dict(SuccessfulExit=False),ThrottleInterval=30,
    StandardOutPath='/var/log/nfa765-lhdc-bridge.log',StandardErrorPath='/var/log/nfa765-lhdc-bridge.log')))
PY
chown root:wheel "$base/runtime/codec-preference.json" /Library/LaunchDaemons/org.nfa765.lhdc.bridge.plist
chmod 644 "$base/runtime/codec-preference.json" /Library/LaunchDaemons/org.nfa765.lhdc.bridge.plist
"$lhdc_base/bin/lhdc_bridge_setup" "$user_uid"
launchctl bootout system/org.nfa765.lhdc.bridge 2>/dev/null || true
launchctl bootstrap system /Library/LaunchDaemons/org.nfa765.lhdc.bridge.plist
codesign --verify --strict "$target"
killall coreaudiod
echo "LHDC module installed; working aptX backend saved in $backup"
