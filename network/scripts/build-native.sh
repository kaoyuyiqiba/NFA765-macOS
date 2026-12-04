#!/bin/zsh
# Native front only. Hardware/backend is built separately by build.sh.
set -eu
cd "${0:A:h}/.."
SDK=$(xcrun --sdk macosx --show-sdk-path)
KH="$SDK/System/Library/Frameworks/Kernel.framework/Headers"
OUT=build/NATIVE-RELEASE
mkdir -p "$OUT/obj"
python3 scripts/airport-stubs.py
COMMON=(-arch x86_64 -mmacosx-version-min=15.5 -mkernel -fno-builtin -fno-common
 -O2 -g -fno-omit-frame-pointer -Wall -isysroot "$SDK" -Ibuild/sdk-overlay -isystem "$KH"
 -DNFA_QUIET=1 -DNFA_TARGETED_DEBUG -DNDEBUG -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT
 '-DQWZ_AIRPORT_VERSION="0.8.0"')
FLAGS=(-std=gnu++17 -fapple-kext -fno-rtti -fno-exceptions -Wno-deprecated-declarations
 -Iairport/abi -DQWZAIRPORT -D__PRIVATE_SPI__ -DAIRPORT_WCL
 -D__IO80211_TARGET=__MAC_15_2 -DIO80211FAMILY_V2 -Wno-inconsistent-missing-override
 -Wno-overloaded-virtual -Wno-unused-private-field -Wno-invalid-offsetof)
OBJS=()
for src in airport/*.cpp; do
 o="$OUT/obj/${src:t:r}.o"
 clang++ "${COMMON[@]}" "${FLAGS[@]}" -c "$src" -o "$o"
 OBJS+=("$o")
done
clang "${COMMON[@]}" -c airport/kmod_info.c -o "$OUT/obj/kmod_info.o"
OBJS+=("$OUT/obj/kmod_info.o")
clang++ -arch x86_64 -mmacosx-version-min=15.5 -isysroot "$SDK" -nostdlib -Xlinker -kext \
 "${OBJS[@]}" -L"$SDK/usr/lib" -lkmodc++ -lkmod -o "$OUT/Nfa765Airport.bin"
BUNDLE="$OUT/Nfa765Airport.kext/Contents"
mkdir -p "$BUNDLE/MacOS"
cp airport/Info.plist "$BUNDLE/Info.plist"
cp "$OUT/Nfa765Airport.bin" "$BUNDLE/MacOS/Nfa765Airport"
dsymutil "$BUNDLE/MacOS/Nfa765Airport" -o "$OUT/Nfa765Airport.kext.dSYM"
codesign -s - -f "$OUT/Nfa765Airport.kext"
python3 scripts/build_metadata.py
echo "Built native optimized DEBUG front (not loaded): $OUT/Nfa765Airport.kext"
