#!/bin/zsh
set -eu
cd "${0:A:h}/.."
[[ ${1:-DEBUG} == DEBUG ]] || { echo 'This candidate requires DEBUG (optimized diagnostics)'; exit 1; }
python3 ../scripts/firmware.py verify
python3 scripts/prepare_sdk.py
python3 - <<'CHECK_ALIASES'
from pathlib import Path
r=Path("../firmware/ath11k/WCN6855")
for name in ["amss.bin","m3.bin","board-2.bin","regdb.bin"]:
 assert (r/"hw2.0"/name).read_bytes()==(r/"hw2.1"/name).read_bytes(), f"Firmware alias mismatch: {name}"
CHECK_ALIASES
SDK=$(xcrun --sdk macosx --show-sdk-path)
KH="$SDK/System/Library/Frameworks/Kernel.framework/Headers"
RD=$(clang -print-resource-dir)
OUT=build/RELEASE
mkdir -p "$OUT/obj"
ARCH=(-arch x86_64 -mmacosx-version-min=15.5)
COMMON=($ARCH -mkernel -fno-builtin -fno-common -O2 -g -fno-omit-frame-pointer -Wall
 -isysroot "$SDK" -Ibuild/sdk-overlay -isystem "$KH" -DNFA_QUIET=1 -DNFA_TARGETED_DEBUG -DNDEBUG -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT '-DQWZ_VERSION="0.8.0"')
CXX=(-std=gnu++17 -fapple-kext -fno-rtti -fno-exceptions -Wno-deprecated-declarations)
BSD=($ARCH -x c -std=gnu11 -mkernel -ffreestanding -fno-builtin -fno-common -O2 -g -fno-omit-frame-pointer
 -nostdinc -isystem "$RD/include" -D_KERNEL -DQWZMAC -DNFA_TARGETED_DEBUG -I compat/include -I openbsd/sys
 -Wall -Wno-sign-conversion -Wno-shorten-64-to-32 -Wno-implicit-int-conversion -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-pointer-sign)
OBJS=()
SOURCES=(${(f)"$(rg '\.c$' config/openbsd-files.txt)"})
for src in openbsd/${^SOURCES} compat/*.c adapter/*.c; do
 o=$OUT/obj/bsd_${src:h:t}_${src:t:r}.o
 clang "${BSD[@]}" -c "$src" -o "$o"; OBJS+=("$o")
done
for src in kext/Nfa765Wifi.cpp kext/Nfa765UserClient.cpp kext/Nfa765AirportBridge.cpp kext/Nfa765Auth.cpp kext/Nfa765AuthRadio.cpp kext/os_bridge.cpp kext/os_lock.cpp kext/os_timer.cpp kext/os_call.cpp kext/qwzlog.cpp; do
 o=$OUT/obj/${src:t:r}.o
 clang++ "${COMMON[@]}" "${CXX[@]}" -c "$src" -o "$o"; OBJS+=("$o")
done
clang $ARCH -c kext/firmware.S -o $OUT/obj/firmware.o; OBJS+=($OUT/obj/firmware.o)
clang "${COMMON[@]}" -c kext/kmod_info.c -o $OUT/obj/kmod_info.o; OBJS+=($OUT/obj/kmod_info.o)
clang++ $ARCH -isysroot "$SDK" -nostdlib -Xlinker -kext "${OBJS[@]}" -L"$SDK/usr/lib" -lkmodc++ -lkmod -o $OUT/Nfa765Wifi.bin
BUNDLE=$OUT/Nfa765Wifi.kext/Contents
mkdir -p "$BUNDLE/MacOS" "$BUNDLE/Resources"
cp kext/Info.plist "$BUNDLE/Info.plist"
cp $OUT/Nfa765Wifi.bin "$BUNDLE/MacOS/Nfa765Wifi"
python3 - <<'FWZIP'
from pathlib import Path
import zipfile
out=Path('build/RELEASE/Nfa765Wifi.kext/Contents/Resources/firmware.zip')
with zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
 for p in sorted(Path('../firmware').rglob('*')):
  if p.is_file():z.write(p,str(p.relative_to('../firmware')))
FWZIP
plutil -lint "$BUNDLE/Info.plist"
dsymutil "$BUNDLE/MacOS/Nfa765Wifi" -o $OUT/Nfa765Wifi.kext.dSYM
nm -u "$BUNDLE/MacOS/Nfa765Wifi" > $OUT/undefined.txt
clang -Wall -O2 -g $ARCH -framework IOKit -framework CoreFoundation tools/nfactl.c -o $OUT/nfactl
clang++ -std=c++17 -Wall -O2 -g $ARCH -framework IOKit -framework CoreFoundation tools/nfatcp.cpp -o $OUT/nfatcp
codesign -s - -f "$OUT/Nfa765Wifi.kext"
python3 scripts/build_metadata.py
echo "Built optimized DEBUG: $OUT/Nfa765Wifi.kext (NOT loaded)"
