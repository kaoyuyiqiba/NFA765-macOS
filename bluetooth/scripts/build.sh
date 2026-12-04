#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."

variant="${1:-DEBUG}"
case "$variant" in
  DEBUG) optimization=(-O0 -g -fno-omit-frame-pointer); debug=1 ;;
  RELEASE) optimization=(-O2); debug=0 ;;
  *) echo 'Usage: bash scripts/build.sh [DEBUG|RELEASE]' >&2; exit 2 ;;
esac

sdk=$(xcrun --sdk macosx --show-sdk-path)
headers="$sdk/System/Library/Frameworks/Kernel.framework/Headers"
base="build/$variant"
object="$base/obj"
contents="$base/Nfa765Bluetooth.kext/Contents"
mkdir -p "$object" "$contents/MacOS" "$contents/Resources/firmware"

shasum -a 256 -c firmware/SHA256SUMS
python3 scripts/embed_firmware.py firmware/windows "$object/Firmware.S" "$object/EmbeddedFirmware.cpp"

common=(-arch x86_64 -mmacosx-version-min=15.5 -isysroot "$sdk" -mkernel
        -fno-builtin -fno-common "${optimization[@]}" -Wall -Wextra -Werror
        -isystem "$headers" -Isrc -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE
        -DAPPLE -DNeXT "-DNFA_BT_DEBUG=$debug")

clang++ "${common[@]}" -std=gnu++17 -fapple-kext -fno-rtti -fno-exceptions \
  -Wno-deprecated-declarations -Wno-unused-parameter \
  -c src/Nfa765Bluetooth.cpp -o "$object/Nfa765Bluetooth.o"
clang++ "${common[@]}" -std=gnu++17 -fapple-kext -fno-rtti -fno-exceptions \
  -c "$object/EmbeddedFirmware.cpp" -o "$object/EmbeddedFirmware.o"
clang "${common[@]}" -c "$object/Firmware.S" -o "$object/Firmware.o"
clang "${common[@]}" -c src/kmod_info.c -o "$object/kmod_info.o"

clang++ -arch x86_64 -mmacosx-version-min=15.5 -isysroot "$sdk" -nostdlib \
  -Xlinker -kext "$object/Nfa765Bluetooth.o" "$object/EmbeddedFirmware.o" \
  "$object/Firmware.o" "$object/kmod_info.o" -L"$sdk/usr/lib" -lkmodc++ -lkmod \
  -o "$contents/MacOS/Nfa765Bluetooth"

cp config/Info.plist "$contents/Info.plist"
ditto firmware/windows "$contents/Resources/firmware/windows"
plutil -lint "$contents/Info.plist"
nm -u "$contents/MacOS/Nfa765Bluetooth" > "$base/undefined-symbols.txt"
codesign --force --sign - "$base/Nfa765Bluetooth.kext"
codesign --verify --strict "$base/Nfa765Bluetooth.kext"
if [[ "$variant" == DEBUG ]]; then
  dsymutil "$contents/MacOS/Nfa765Bluetooth" -o "$base/Nfa765Bluetooth.dSYM"
fi
file "$contents/MacOS/Nfa765Bluetooth"
echo "Built $base/Nfa765Bluetooth.kext (not installed or loaded)."
