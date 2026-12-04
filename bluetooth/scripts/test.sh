#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/tests
shasum -a 256 -c firmware/SHA256SUMS
clang++ -std=c++17 -Wall -Wextra -Werror -Isrc tests/firmware_core.cpp \
  -o build/tests/firmware_core
build/tests/firmware_core firmware/windows
python3 scripts/embed_firmware.py firmware/windows build/tests/Firmware.S \
  build/tests/EmbeddedFirmware.cpp
count_dfu=$(find firmware/windows -maxdepth 1 -name '*.dfu' | wc -l | tr -d ' ')
count_rows=$(rg -c 'FirmwareKind::' build/tests/EmbeddedFirmware.cpp)
test "$count_dfu" = "$count_rows"
echo "Firmware parser/selector tests passed for $count_dfu DFU files."
