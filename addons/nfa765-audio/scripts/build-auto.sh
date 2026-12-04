#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bundle='build/NFA765 aptX Auto.app'
# Runtime is installed separately: backend updates must not invalidate TCC consent.
rm -rf "$bundle/Contents/Resources/runtime"
mkdir -p "$bundle/Contents/MacOS"
clang++ -std=c++17 -O2 -fobjc-arc -Wall -Wextra -Werror tools/auto_launcher.mm \
  -framework Cocoa -framework ApplicationServices -o "$bundle/Contents/MacOS/NfaAptxAuto"
/usr/bin/python3 - "$bundle" <<'PY'
import plistlib,sys
from pathlib import Path
p=Path(sys.argv[1])/'Contents/Info.plist'
p.write_bytes(plistlib.dumps(dict(CFBundleIdentifier='org.nfa765.aptx.auto',CFBundleExecutable='NfaAptxAuto',
    CFBundleName='NFA765 aptX Auto',CFBundlePackageType='APPL',CFBundleVersion='0.1.2',
    CFBundleShortVersionString='0.1.2',LSUIElement=True,
    NSBluetoothAlwaysUsageDescription='自动连接 IE 80S BT 并传输 aptX 音频。',
    NSAppleEventsUsageDescription='通过 macOS 原生蓝牙设置交接 aptX 音频连接。')))
PY
codesign --force --sign - "$bundle"
codesign --verify --deep --strict "$bundle"
