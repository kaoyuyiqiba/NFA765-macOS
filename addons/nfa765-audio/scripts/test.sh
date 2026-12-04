#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash scripts/build.sh
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc -Ithird_party/libfreeaptx \
  tests/component_test.cpp -Lbuild -lNfaAptxComponent -lfreeaptx -framework AudioToolbox \
  -Wl,-rpath,@executable_path -o build/component_test
build/component_test
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc src/Avdtp.cpp tests/avdtp_test.cpp -o build/avdtp_test
build/avdtp_test
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Ithird_party/libfreeaptx \
  tests/codec_quality_test.cpp -Lbuild -lfreeaptx -Wl,-rpath,@executable_path -o build/codec_quality_test
build/codec_quality_test
