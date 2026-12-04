#!/bin/zsh
set -e
if [[ -f '/Library/Application Support/NFA765 aptX/auto-service.py' ]]; then
  exec /usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' start
fi
cd "$(dirname "$0")"
exec /usr/bin/python3 scripts/start-aptx.py --quiet
