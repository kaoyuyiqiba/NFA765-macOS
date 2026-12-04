#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
flags=(-std=c++17 -fobjc-arc -Wall -Wextra -Werror)
clang++ "${flags[@]}" tools/native_api_probe.mm -framework Foundation -framework IOBluetooth -framework CoreAudio -o build/native_api_probe
clang++ "${flags[@]}" tools/native_disconnect.mm -framework Foundation -framework IOBluetooth -o build/native_disconnect
clang++ "${flags[@]}" -Isrc tools/avdtp_probe.mm src/Avdtp.cpp -framework Foundation -framework IOBluetooth -o build/avdtp_probe
clang++ "${flags[@]}" -Isrc -Ithird_party/libfreeaptx tools/classic_channel_probe.mm src/Avdtp.cpp src/Media.cpp -Lbuild -lfreeaptx -Wl,-rpath,@executable_path -framework Foundation -framework IOBluetooth -framework CoreBluetooth -o build/classic_channel_probe
clang++ "${flags[@]}" tools/native_reconnect.mm -framework Foundation -framework IOBluetooth -framework CoreBluetooth -o build/native_reconnect
clang++ "${flags[@]}" tools/mobile_service_probe.mm -framework Foundation -o build/mobile_service_probe
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc tools/bridge_setup.cpp -o build/bridge_setup
clang++ -std=c++17 -O2 -Wall -Wextra -Werror tools/audio_output.cpp -framework CoreAudio -framework CoreFoundation -o build/audio_output

clang++ -std=c++17 -O2 -fobjc-arc -Wall -Wextra -Werror tools/native_ui.mm -framework Cocoa -o build/native_ui

clang++ -std=c++17 -O2 -fobjc-arc -Wall -Wextra -Werror tools/native_connect.mm -framework Foundation -framework IOBluetooth -o build/native_connect
