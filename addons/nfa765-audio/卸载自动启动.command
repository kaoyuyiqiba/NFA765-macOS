#!/bin/zsh
set -e
cd "$(dirname "$0")"
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' uninstall
sudo /bin/bash scripts/uninstall-auto.sh
