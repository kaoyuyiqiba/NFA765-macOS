#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
cmake=build/toolchain/cmake/data/bin/cmake
"$cmake" -S third_party/lhdc_codes -B build/lhdc-native \
  -DCMAKE_BUILD_TYPE=Release -DLHDC_BUILD_AR=OFF -DLHDC_ENCODER_WITH_AR=OFF \
  -DLHDC_BUILD_BUNDLE=OFF -DLHDC_BUILD_TESTS=ON -DAUDIO_MATH_FFT_BITEXACT_SSE2=OFF
"$cmake" --build build/lhdc-native -j 4
libs=(build/lhdc-native/encoder/liblhdc_encoder.a
      build/lhdc-native/decoder/liblhdc_decoder_v4.a
      build/lhdc-native/liblhdc_dsp.a build/lhdc-native/liblhdc_platform.a
      build/lhdc-native/common/liblhdc_common.a
      build/lhdc-native/audio_codec_common/core/libaudio_common_core.a
      build/lhdc-native/audio_codec_common/math/libaudio_math.a)
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc \
  -Ithird_party/lhdc_codes/lhdc/decoder/include tools/lhdc_roundtrip.cpp \
  "${libs[@]}" -o build/lhdc_roundtrip
clang++ -std=c++17 -O2 -fobjc-arc -Wall -Wextra -Werror -DNFA_CODEC_LHDC \
  -Isrc -Ithird_party/libfreeaptx tools/classic_channel_probe.mm src/Avdtp.cpp src/Media.cpp src/Lhdc.cpp \
  "${libs[@]}" -Lbuild -lfreeaptx -Wl,-rpath,@executable_path \
  -framework Foundation -framework IOBluetooth -framework CoreBluetooth -o build/lhdc_channel_probe
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc \
  tests/lhdc_transport_test.cpp src/Lhdc.cpp src/Avdtp.cpp -o build/lhdc_transport_test
build/lhdc_transport_test
bash scripts/build-lhdc-hal.sh
