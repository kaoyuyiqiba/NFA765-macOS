#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
build/lhdc_transport_test
for version in 1 2 3; do build/lhdc_roundtrip "$version"; done
if [[ -f build/lhdc-music-reference.f32 ]]; then build/lhdc_roundtrip 1 build/lhdc-music-reference.f32; fi
flags=(-std=c++17 -O2 -Wall -Wextra -Werror -Isrc -DNFA_CODEC_LHDC)
flags+=(-DNFA_APTX_BRIDGE_NAME='"/org.nfa765.lhdc.test.v2"')
clang++ "${flags[@]}" -fblocks -fvisibility=hidden -bundle src/NativeAudioPlugin.cpp \
  -framework CoreAudio -framework CoreFoundation -Wl,-exported_symbol,_NfaLhdcAudioFactory \
  -o build/lhdc-hal-test-plugin.bundle
clang++ "${flags[@]}" -DNFA_HAL_TEST_BUNDLE='"build/lhdc-hal-test-plugin.bundle"' \
  tests/hal_test.cpp -framework CoreAudio -framework CoreFoundation -o build/lhdc_hal_test
build/lhdc_hal_test
/usr/bin/python3 tests/auto_service_test.py
