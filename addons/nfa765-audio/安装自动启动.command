#!/bin/zsh
set -e
cd "$(dirname "$0")"
if [[ -f '/Library/Application Support/NFA765 aptX/auto-service.py' ]]; then
  /usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' stop
fi
sudo /bin/bash scripts/install-auto.sh "$(id -un)"
/usr/bin/python3 scripts/auto-service.py start
