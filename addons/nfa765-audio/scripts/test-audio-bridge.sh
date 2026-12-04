#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash scripts/build-hal.sh
flags=(-std=c++17 -O2 -Wall -Wextra -Werror -Isrc -Ithird_party/libfreeaptx)
flags+=(-DNFA_APTX_BRIDGE_NAME='"/org.nfa765.aptx.test.v2"')
library=build
if [[ ${SANITIZE:-0} == 1 ]]; then
  flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  library=build-sanitized
fi
clang++ "${flags[@]}" tests/bridge_test.cpp src/Media.cpp -L"$library" -lfreeaptx -Wl,-rpath,@executable_path/../"$library" -o build/bridge_test
build/bridge_test
clang++ "${flags[@]}" -fblocks -fvisibility=hidden -bundle src/NativeAudioPlugin.cpp \
  -framework CoreAudio -framework CoreFoundation -Wl,-exported_symbol,_NfaAptxAudioFactory -o build/hal-test-plugin.bundle
clang++ "${flags[@]}" tests/hal_test.cpp -framework CoreAudio -framework CoreFoundation -o build/hal_test
build/hal_test
