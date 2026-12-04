#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build-sanitized
flags=(-O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
clang -std=c11 "${flags[@]}" -fPIC -Ithird_party/libfreeaptx \
  -dynamiclib third_party/libfreeaptx/freeaptx.c -install_name @rpath/libfreeaptx.dylib \
  -o build-sanitized/libfreeaptx.dylib
clang++ -std=c++17 "${flags[@]}" -fPIC -Isrc -Ithird_party/libfreeaptx \
  -dynamiclib src/AptxComponent.cpp -Lbuild-sanitized -lfreeaptx \
  -framework AudioToolbox -framework CoreFoundation -install_name @rpath/libNfaAptxComponent.dylib \
  -Wl,-rpath,@loader_path -o build-sanitized/libNfaAptxComponent.dylib
clang++ -std=c++17 "${flags[@]}" -Isrc -Ithird_party/libfreeaptx tests/component_test.cpp \
  -Lbuild-sanitized -lNfaAptxComponent -lfreeaptx -framework AudioToolbox \
  -Wl,-rpath,@executable_path -o build-sanitized/component_test
build-sanitized/component_test
clang++ -std=c++17 "${flags[@]}" -Isrc src/Avdtp.cpp tests/avdtp_test.cpp -o build-sanitized/avdtp_test
build-sanitized/avdtp_test
clang++ -std=c++17 "${flags[@]}" -Ithird_party/libfreeaptx tests/codec_quality_test.cpp \
  -Lbuild-sanitized -lfreeaptx -Wl,-rpath,@executable_path -o build-sanitized/codec_quality_test
build-sanitized/codec_quality_test
clang++ -std=c++17 "${flags[@]}" -DNFA_APTX_BRIDGE_NAME='"/org.nfa765.aptx.test.v2"' -Isrc -Ithird_party/libfreeaptx tests/bridge_test.cpp src/Media.cpp \
  -Lbuild-sanitized -lfreeaptx -Wl,-rpath,@executable_path -o build-sanitized/bridge_test
build-sanitized/bridge_test
