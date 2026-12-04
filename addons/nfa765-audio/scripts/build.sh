#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
clang -std=c11 -O3 -Wall -Wextra -Werror -fPIC -Ithird_party/libfreeaptx \
  -dynamiclib third_party/libfreeaptx/freeaptx.c -install_name @rpath/libfreeaptx.dylib \
  -o build/libfreeaptx.dylib
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -fPIC -Isrc -Ithird_party/libfreeaptx \
  -dynamiclib src/AptxComponent.cpp -Lbuild -lfreeaptx \
  -framework AudioToolbox -framework CoreFoundation -install_name @rpath/libNfaAptxComponent.dylib \
  -Wl,-rpath,@loader_path -o build/libNfaAptxComponent.dylib
echo 'Built local libraries only. No system installation or Bluetooth changes.'
