#!/bin/zsh
set -e
cd "$(dirname "$0")"
sudo build/bridge_setup "$(id -u)"
sudo bash scripts/install-hal.sh
