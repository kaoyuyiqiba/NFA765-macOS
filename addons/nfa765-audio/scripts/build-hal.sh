#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bundle=build/NfaAptx.driver
mkdir -p "$bundle/Contents/MacOS" "$bundle/Contents/Resources"
clang++ -std=c++17 -O2 -Wall -Wextra -Werror -fblocks -fvisibility=hidden -Isrc \
  -bundle src/NativeAudioPlugin.cpp -framework CoreAudio -framework CoreFoundation \
  -Wl,-exported_symbol,_NfaAptxAudioFactory -o "$bundle/Contents/MacOS/NfaAptx"
cat > "$bundle/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>org.nfa765.aptx.audio</string>
<key>CFBundleExecutable</key><string>NfaAptx</string>
<key>CFBundleName</key><string>NFA765 aptX Native Audio</string>
<key>CFBundlePackageType</key><string>BNDL</string>
<key>CFBundleVersion</key><string>0.1.1</string>
<key>CFBundleShortVersionString</key><string>0.1.1</string>
<key>CFPlugInDynamicRegistration</key><false/>
<key>CFPlugInFactories</key><dict><key>BE72BF1D-289D-4425-B18D-5725E18E7651</key><string>NfaAptxAudioFactory</string></dict>
<key>CFPlugInTypes</key><dict><key>443ABAB8-E7B3-491A-B985-BEB9187030DB</key><array><string>BE72BF1D-289D-4425-B18D-5725E18E7651</string></array></dict>
</dict></plist>
PLIST
codesign --force --sign - "$bundle"
plutil -lint "$bundle/Contents/Info.plist"
