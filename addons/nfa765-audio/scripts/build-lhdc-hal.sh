#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bundle=build/NfaLhdc.driver
mkdir -p "$bundle/Contents/MacOS" "$bundle/Contents/Resources"
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -fblocks -fvisibility=hidden -Isrc \
  -DNFA_CODEC_LHDC -bundle src/NativeAudioPlugin.cpp -framework CoreAudio -framework CoreFoundation \
  -Wl,-exported_symbol,_NfaLhdcAudioFactory -o "$bundle/Contents/MacOS/NfaLhdc"
/usr/bin/python3 - "$bundle" <<'PY'
import plistlib,sys
from pathlib import Path
factory='82050259-BD77-420C-9BDE-C9E5DB267652'
p=Path(sys.argv[1])/'Contents/Info.plist'
p.write_bytes(plistlib.dumps(dict(CFBundleIdentifier='org.nfa765.lhdc.audio',CFBundleExecutable='NfaLhdc',
    CFBundleName='NFA765 LHDC Native Audio',CFBundlePackageType='BNDL',CFBundleVersion='0.2.0',
    CFBundleShortVersionString='0.2.0',CFPlugInDynamicRegistration=False,
    CFPlugInFactories={factory:'NfaLhdcAudioFactory'},
    CFPlugInTypes={'443ABAB8-E7B3-491A-B985-BEB9187030DB':[factory]})))
PY
codesign --force --sign - "$bundle"
plutil -lint "$bundle/Contents/Info.plist"
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -Isrc -DNFA_CODEC_LHDC \
  tools/bridge_setup.cpp -o build/lhdc_bridge_setup
