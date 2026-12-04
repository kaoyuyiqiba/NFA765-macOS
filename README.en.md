# NFA765 macOS · Wi-Fi & Bluetooth

[简体中文 / Bilingual homepage](README.md#简体中文) | **English**

Experimental macOS wireless support for **Qualcomm NFA765 / WCN6855**, bringing native Wi-Fi menus, Bluetooth pairing and aptX / LHDC Sound outputs together in one project overview. This repository contains Wi-Fi source and firmware, the Bluetooth audio extension, and a sanitized OpenCore reference from the test machine.

## Features, versions and entry points

| Feature | Version / format | Support and entry point |
| --- | --- | --- |
| Wi-Fi networking | **0.8.0** | Native menu, 2.4/5 GHz, experimental 6 GHz SAE, HE 80/160 MHz; [combined package](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0-unified) |
| Bluetooth pairing and connection | Historical audio-development baseline **0.5** | Native macOS Bluetooth settings; OC separately records Nfa765Bluetooth **0.1.0**, a different version reference |
| Classic aptX audio | Extension **0.2.0 experimental**; 44.1 kHz stereo, 352.8 kbps | Native Sound output, volume and mute; [installation and automatic connection](addons/nfa765-audio/README.en.md) |
| LHDC V2 audio | Same extension **0.2.0 experimental**; 44.1 kHz / 24-bit, target 400 kbps variable bitrate | Tested with IE 80S BT; [validation and aptX fallback](addons/nfa765-audio/README.en.md) |
| OpenCore reference | **1.0.8** | [Sanitized machine-specific configuration, Chinese](OpenCore/README.md); hardware adaptation required |

Wi-Fi, the Bluetooth base and the audio extension have separate version numbers. A unified repository and homepage do not make them one driver version; the audio extension does not replace the Wi-Fi drivers or EFI.

## Features and validation

### Wi-Fi

- Native Wi-Fi menu and 2.4/5 GHz scanning/connection paths; 6 GHz SAE is experimental.
- HE 80/160 MHz negotiation; **no claim of 320 MHz support**. PHY rate is not download throughput.
- One hardware check each passed for initial fixed private address connection, disconnect/reconnect, and returning to the factory address when private addressing was disabled.
- Initial connection with a new rotating private address passed: macOS reported rotating mode, Mac/AP addresses agreed, authentication and DHCP succeeded, and a short ping test passed.
- macOS generates addresses and controls the rotation schedule. The driver serializes address changes, clears authentication state from the old identity, and rejects stale completion events.
- **The next scheduled address rotation, sleep/wake, cross-hardware compatibility and long-term stability remain unverified.**
- **Performance and stability under sustained simultaneous upload/download remain unresolved.** Short ping tests do not establish load-test success.

The implementation uses OpenBSD qwx/net80211 with a macOS compatibility layer, a separate Airport frontend for the system menu, and a user-space SAE authentication service.

### Bluetooth and native audio

The [aptX / LHDC audio module](addons/nfa765-audio/README.en.md) is independent of Wi-Fi 0.8.0. Its version is **0.2.0 experimental**; the Bluetooth baseline used during development remains **0.5**. It does not replace the repository's Wi-Fi drivers or OpenCore configuration.

- Uses native macOS pairing and Sound output selection, volume and mute, with separate aptX / LHDC output devices.
- Tested with IE 80S BT: Classic aptX and **LHDC V2, 44.1 kHz / 24-bit stereo, target 400 kbps variable bitrate**. The user confirmed normal music playback.
- LHDC passed 90 seconds of playback, pause/resume, and automatic recovery after the transport process was terminated. These hardware results were recorded on **2026-11-06**; hardware tests were not repeated for this upload.
- **Actual reboot, sleep/wake, long-term stability and other headsets remain untested.** The implementation uses an experimental classic Bluetooth transport in a user process.

[Build, installation, automatic connection and aptX fallback](addons/nfa765-audio/README.en.md) · [Third-party notices](addons/nfa765-audio/THIRD_PARTY_NOTICES.md) · [Validation records](addons/nfa765-audio/research/lhdc/validation.json)

Classic aptX uses **44.1 kHz stereo at 352.8 kbps**. LHDC's 24-bit setting describes encoder input depth, not lossless audio. aptX HD / Adaptive / Lossless are not implemented; LHDC V3 / V4 / V5 headset endpoints remain unverified.

During transport handoff, Bluetooth settings may report “Not Connected” while native Sound playback remains functional. Headset microphone, calls, AVRCP buttons and integrated battery reporting are not implemented. Connection automation currently targets the test machine's **Chinese Sequoia settings layout**; English documentation does not imply English System Settings automation support.

## Tested system and build

| Item | Tested configuration |
| --- | --- |
| OS | macOS Sequoia **15.8.1** |
| OS build | **24H32** |
| Kernel | Darwin **24.6.0** |
| Architecture | Intel **x86_64**; Apple Silicon is untested |
| OpenCore | **1.0.8** |
| SMBIOS | **iMacPro1,1**, emulated by OC |
| Wi-Fi drivers | Nfa765Wifi + Nfa765Airport, both **0.8.0** |
| Actual build configuration | **Optimized DEBUG**, `-O2 -g`, retaining targeted diagnostics and symbols |

A GitHub Release is a download page, not a claim that these binaries are a logging-free RELEASE build or stable. The native IO80211/Skywalk ABI has only been checked against **24H32**; other OS versions, builds and architectures are unverified.

## Test hardware

| Component | Configuration |
| --- | --- |
| CPU | **Intel Q1LR**, confirmed by the user. The system reports Genuine Intel 0000 with CPUID spoofing; this does not identify a retail model |
| Motherboard | **Model not yet confirmed**; ACPI, USB mapping and PCI paths are machine-specific |
| Memory | **16 GB DDR4**, 2 × 8 GB, system-reported **2667 MHz**, King Tiger Technology |
| Discrete GPU | **AMD Radeon Instinct MI50 / Vega 20, 16 GB**, Radeon VII compatibility configuration, device-id `0x66a1` |
| Integrated GPU | Disabled with `-wegnoigpu`; acceleration untested |
| Wi-Fi | **Qualcomm NFA765 / WCN6855**, replacing the previous DW1560 |
| Ethernet | **Realtek RTL8168H/8111H Gigabit**, RealtekRTL8111 driver |
| NVMe | **Samsung PM961 series, MZVLW1T0HMLH-000H1, approximately 1 TB** |
| Display | **Acer B286HK**, 3840 × 2160 at 60 Hz over DisplayPort, HiDPI scaling |
| Audio | AppleALC with `alcid=12`; the audio codec model has not been independently confirmed |
| Bluetooth in OC | **Nfa765Bluetooth 0.1.0** is a separate OC component, outside Wi-Fi 0.8.0's version and validation scope |

The system's reported core count is affected by topology drivers and spoofing; it is not treated as the Q1LR's original specification.

## Downloads, installation and configuration

### Wi-Fi and OpenCore

[Combined Wi-Fi + Bluetooth + OC prerelease](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0-unified):

- `NFA765-0.8.0-WiFi-Bluetooth-OC-macOS15.8.1.zip`: both Wi-Fi drivers and SAE, Bluetooth components and preference script, aptX/LHDC audio, sanitized OC, complete source and Chinese/English instructions.
- `NFA765-0.8.0-Symbols.zip`: dSYM files matching the Wi-Fi drivers.
- `SHA256SUMS.txt`: asset checksums; per-file hashes are also included inside the package.
- [Bilingual combined-release notes](发布说明-0.8.0-unified.md): component versions, deployment and validation limits.

The audio source is in [`addons/nfa765-audio`](addons/nfa765-audio/README.en.md); the combined download includes its prebuilt installation files under `Audio/`.

[OpenCore documentation, Chinese](OpenCore/README.md) describes sanitization and deployment requirements; see the [component inventory](OpenCore/组件清单.json). The reference removes machine identities, old backups and other OS boot files, retaining the recorded enabled-component state. It is machine-specific, not a universal EFI or a substitute for a complete personal recovery backup. Other machines must generate their own SMBIOS identities and adapt USB, ACPI, CPU, GPU and device paths.

### Bluetooth and aptX / LHDC

The [audio module source and installation guide](addons/nfa765-audio/README.en.md) covers first-time aptX setup, the LHDC upgrade and permissions. The combined package includes audio source and prebuilt installation files.

After installing the automatic service, check the actual codec and default output:

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' status
```

Run only one of these commands to select the automatic connection preference. The tool stops the old session before starting the chosen codec:

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' aptx
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' lhdc
```

Installing audio adds a separate HAL and user-space service. Preserve the authorized launcher's signature during upgrades. See the [audio guide](addons/nfa765-audio/README.en.md) for prerequisites, initial permissions and build steps.

## Build and checks

### Wi-Fi

Requires Intel macOS, Xcode Command Line Tools and a matching Kernel SDK. From the repository root:

```sh
cd network
python3 ../scripts/firmware.py verify
zsh scripts/test-compat.sh
sh scripts/test-airport-scan.sh
sh scripts/test-sae-userclient.sh
zsh scripts/build.sh DEBUG
zsh scripts/build-native.sh
```

Outputs: `network/build/RELEASE/Nfa765Wifi.kext` and `network/build/NATIVE-RELEASE/Nfa765Airport.kext`. The directory names do not change the optimized DEBUG configuration. Both drivers must be used together.

Build the SAE service separately:

```sh
python3 scripts/sae_dependencies.py verify
python3 scripts/sae_dependencies.py build
python3 scripts/build-sae.py
```

Recorded checks: **3,944 compatibility checks** and **991 authentication checks**, with zero failures; native regression, signing, kernel symbol provider and ABI checks passed. These tests exercise production functions with simulated hardware boundaries and do not establish long-term hardware stability. Back up the complete EFI before deployment and reboot manually to apply driver changes. Do not hot-unload the kernel drivers while networking is active. `network/distribution/` retains historical documents; this README and the current release notes take precedence.

### Bluetooth audio

[Audio build and tests](addons/nfa765-audio/README.en.md) cover protocol fragmentation and sequence wrap, HAL lifecycle/volume/mute/PCM/clock, and six automatic-service checks. Protocol and music encode/decode passed ASan / UBSan. Upstream CTest was **41/43 passing**; the white-noise diagnostic measured **16.38 dB SNR**, below its provisional 18 dB target. Consult the [full validation records](addons/nfa765-audio/research/lhdc/validation.json); short listening tests do not establish stability or quality for all input signals.

## Licenses

See [NOTICE](network/NOTICE.md), [upstream notices](network/NOTICE.upstream.md) and individual file copyrights. Wi-Fi macOS bridge/frontend changes are GPL-2.0-only; OpenBSD code, SAE dependencies and firmware retain their own licenses. Windows `.sys` drivers are not included. Wi-Fi firmware retains its original provenance. The Bluetooth loader embeds original DFU resources from the user-supplied Windows package; see [Bluetooth source provenance and hashes](bluetooth/reference/SOURCES.md). These resources are not represented as open-source Linux firmware.

The audio module has separate [third-party notices](addons/nfa765-audio/THIRD_PARTY_NOTICES.md): the LHDC encoder is GPL-3.0 and libfreeaptx is LGPL-2.1-or-later. OC components retain their upstream metadata and available licenses; publication here does not relicense them.
