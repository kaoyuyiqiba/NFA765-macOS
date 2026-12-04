#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ $EUID -ne 0 ]]; then echo 'Run with sudo after building and testing.' >&2; exit 2; fi
if pgrep -f 'classic_channel_probe .*--bridge' >/dev/null; then
  echo 'Stop the aptX session before updating its native output.' >&2; exit 2
fi
target=/Library/Audio/Plug-Ins/HAL/NfaAptx.driver
codesign --verify --strict build/NfaAptx.driver
if [[ -e "$target" ]]; then
  backup="/Library/Application Support/NFA765 aptX/backups/$(date +%Y%m%d-%H%M%S)/NfaAptx.driver"
  mkdir -p "$(dirname "$backup")"
  mv "$target" "$backup"
  echo "Previous independent module saved: $backup"
fi
mkdir -p /Library/Audio/Plug-Ins/HAL
ditto build/NfaAptx.driver "$target"
chown -R root:wheel "$target"
chmod -R go-w "$target"
codesign --verify --strict "$target"
killall coreaudiod
echo 'Installed independent native aptX audio output. EFI and the 0.5 base are unchanged.'
