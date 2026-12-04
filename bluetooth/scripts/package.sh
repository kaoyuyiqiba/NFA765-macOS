#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."

version=0.1.0
name="NFA765-Bluetooth-${version}-RELEASE-原生界面候选包"
target="dist/$name"
archive="dist/$name.zip"
desktop="/Users/tia/Desktop/$name"

test ! -e "$target" || { echo "$target already exists" >&2; exit 1; }
test ! -e "$archive" || { echo "$archive already exists" >&2; exit 1; }
test ! -e "$desktop" || { echo "$desktop already exists" >&2; exit 1; }

bash scripts/test.sh
bash scripts/build.sh RELEASE
mkdir -p "$target/Source/bluetooth"
ditto build/RELEASE/Nfa765Bluetooth.kext "$target/Nfa765Bluetooth.kext"
for item in README.md config firmware reference scripts src tests; do
  ditto "$item" "$target/Source/bluetooth/$item"
done

(
  cd "$target"
  shasum -a 256 Nfa765Bluetooth.kext/Contents/MacOS/Nfa765Bluetooth \
    Nfa765Bluetooth.kext/Contents/Info.plist > SHA256SUMS.txt
)
ditto "$target" "$desktop"
ditto -c -k --sequesterRsrc --keepParent "$target" "$archive"
echo "$target"
echo "$archive"
echo "$desktop"
