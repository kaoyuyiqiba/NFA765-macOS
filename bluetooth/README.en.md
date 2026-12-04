# NFA765 / WCN6855 Bluetooth firmware loader

[简体中文](README.md) | [Project homepage](../README.md#english)

Corresponding source for **Nfa765Bluetooth 0.1.0**, matching the binary included in the sanitized OC snapshot. The historical “Bluetooth base 0.5” label refers to the audio-development backup, not this kext's CFBundleVersion.

The loader initializes the **USB 0489:E0E1** WCN6855 controller and releases the USB interfaces to the native macOS Bluetooth stack. Pairing and the system interface remain native. The combined release includes the recorded OC dependencies BrcmFirmwareData, BrcmPatchRAM3 and BlueToolFixup; Lilu remains in the OC configuration.

Firmware initialization follows Linux btusb's WCN6855 sequence and ROM/board/version selection. Provenance is pinned in [reference/SOURCES.md](reference/SOURCES.md). The original DFU resources come from the user-provided Windows package, with hashes in `firmware/SHA256SUMS`; Windows `.sys` drivers are not included. Firmware resources retain their vendor rights and must not be relabeled as open-source Linux firmware. Referenced code notices are retained.

## Build and test

Requires Intel macOS, Xcode Command Line Tools and compatible kernel headers:

```sh
bash scripts/test.sh
bash scripts/build.sh RELEASE
```

Output: `build/RELEASE/Nfa765Bluetooth.kext`. These commands do not install drivers, modify EFI or reboot.

## Native Sequoia initialization

On the tested Darwin 24.6.0 / USB 0489:E0E1 system, a native Bluetooth preference selects the legacy advertising path. Only apply this workaround when the matched hardware requires it; a working installation does not need to be reconfigured:

```sh
sudo /usr/bin/python3 scripts/configure-native.py apply --backup /path/to/new-backup.plist
sudo /usr/bin/python3 scripts/configure-native.py status
```

The backup path must not exist. The script preserves other settings and writes `LE/SupportsMultipleAdvertising=false` to root's `com.apple.MobileBluetooth.debug` preferences. macOS reads it during native stack initialization; copying EFI alone does not apply this preference. Keep the generated private backup locally.

Restore the previous value of this key:

```sh
sudo /usr/bin/python3 scripts/configure-native.py restore --backup /path/to/new-backup.plist
```

The [audio module](../addons/nfa765-audio/README.en.md) separately records successful IE 80S BT aptX / LHDC playback. That does not establish cold-boot DFU, sleep/wake, microphone, calls, AirDrop, Continuity or long-term reliability. Deploy only after adapting and backing up your EFI; no automatic reboot is provided.
