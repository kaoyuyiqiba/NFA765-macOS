#!/bin/bash
set -euo pipefail
if [[ $EUID -ne 0 ]]; then echo 'Run with sudo after stopping the aptX session.' >&2; exit 2; fi
if pgrep -f 'classic_channel_probe .*--bridge' >/dev/null; then
  echo 'Stop the aptX session before removing its native output.' >&2; exit 2
fi
target=/Library/Audio/Plug-Ins/HAL/NfaAptx.driver
if [[ -d "$target" ]]; then
  backup="/Library/Application Support/NFA765 aptX/backups/uninstalled-$(date +%Y%m%d-%H%M%S)/NfaAptx.driver"
  mkdir -p "$(dirname "$backup")"
  mv "$target" "$backup"
  killall coreaudiod
  echo "Independent module moved to: $backup"
fi
echo 'Reconnect IE 80S BT in native Bluetooth settings to use the original audio output.'
