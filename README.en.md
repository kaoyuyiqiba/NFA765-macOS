# NFA765 macOS Wi-Fi and Bluetooth Audio

[简体中文](README.md) | **English**

Experimental macOS support for **Qualcomm NFA765 / WCN6855**. This repository contains Wi-Fi source and firmware, an independent aptX / LHDC Bluetooth audio module, and a sanitized OpenCore configuration from the test machine.

## Components and versions

| Component | Version | Documentation |
| --- | --- | --- |
| Wi-Fi drivers | **0.8.0** | Native Wi-Fi menu, Nfa765Wifi / Nfa765Airport; [downloads](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0) |
| aptX / LHDC audio extension | **0.2.0 experimental** | [English guide](addons/nfa765-audio/README.en.md) · [中文说明](addons/nfa765-audio/README.md) |
| Bluetooth base | **0.5 (historical baseline during audio development)** | Independent of the Wi-Fi and audio versions; see the OC component record below |
| OpenCore reference configuration | **1.0.8** | [Sanitization and deployment notes, Chinese](OpenCore/README.md); specific to the test machine |

## Native Bluetooth audio extension

The [aptX / LHDC audio module](addons/nfa765-audio/README.en.md) is independent of Wi-Fi 0.8.0. Its version is **0.2.0 experimental**; the Bluetooth baseline used during development remains **0.5**. It does not replace the repository's Wi-Fi drivers or OpenCore configuration.

- Uses native macOS pairing and Sound output selection, volume and mute, with separate aptX / LHDC output devices.
- Tested with IE 80S BT: Classic aptX and **LHDC V2, 44.1 kHz / 24-bit stereo, target 400 kbps variable bitrate**. The user confirmed normal music playback.
- LHDC passed 90 seconds of playback, pause/resume, and automatic recovery after the transport process was terminated. These hardware results were recorded on **2026-11-06**; hardware tests were not repeated for this upload.
- **Actual reboot, sleep/wake, long-term stability and other headsets remain untested.** The implementation uses an experimental classic Bluetooth transport in a user process.

[Build, installation, automatic connection and aptX fallback](addons/nfa765-audio/README.en.md) · [Third-party notices](addons/nfa765-audio/THIRD_PARTY_NOTICES.md) · [Validation records](addons/nfa765-audio/research/lhdc/validation.json)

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

## Wi-Fi features and limitations

- Native Wi-Fi menu and 2.4/5 GHz scanning/connection paths; 6 GHz SAE is experimental.
- HE 80/160 MHz negotiation; **no claim of 320 MHz support**. PHY rate is not download throughput.
- One hardware check each passed for initial fixed private address connection, disconnect/reconnect, and returning to the factory address when private addressing was disabled.
- Initial connection with a new rotating private address passed: macOS reported rotating mode, Mac/AP addresses agreed, authentication and DHCP succeeded, and a short ping test passed.
- macOS generates addresses and controls the rotation schedule. The driver serializes address changes, clears authentication state from the old identity, and rejects stale completion events.
- **The next scheduled address rotation, sleep/wake, cross-hardware compatibility and long-term stability remain unverified.**
- **Performance and stability under sustained simultaneous upload/download remain unresolved.** Short ping tests do not establish load-test success.

The implementation uses OpenBSD qwx/net80211 with a macOS compatibility layer, a separate Airport frontend for the system menu, and a user-space SAE authentication service.

## Downloads and OpenCore

[Wi-Fi v0.8.0 release](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0):

- `NFA765-0.8.0-macOS15.8.1-24H32-DEBUG.zip`: both Wi-Fi drivers, firmware, tools, SAE service and Chinese instructions.
- `NFA765-0.8.0-Symbols.zip`: corresponding dSYM files.
- `OpenCore-1.0.8-Q1LR-MI50-NFA765-Sanitized.zip`: sanitized OC configuration from the test machine.
- `SHA256SUMS.txt`: asset checksums. Source is available through GitHub's source download or a clone.

The audio extension is in [`addons/nfa765-audio`](addons/nfa765-audio/README.en.md); the Wi-Fi release assets above are not an LHDC installer.

[OpenCore documentation, Chinese](OpenCore/README.md) describes sanitization and deployment requirements; see the [component inventory](OpenCore/组件清单.json). The reference removes machine identities, old backups and other OS boot files, retaining the recorded enabled-component state. It is machine-specific, not a universal EFI or a substitute for a complete personal recovery backup. Other machines must generate their own SMBIOS identities and adapt USB, ACPI, CPU, GPU and device paths.

## Wi-Fi build and checks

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

## Licenses

See [NOTICE](network/NOTICE.md), [upstream notices](network/NOTICE.upstream.md) and individual file copyrights. Wi-Fi macOS bridge/frontend changes are GPL-2.0-only; OpenBSD code, SAE dependencies and firmware retain their own licenses. Windows drivers and firmware extracted from proprietary Windows drivers are not included.

The audio module has separate [third-party notices](addons/nfa765-audio/THIRD_PARTY_NOTICES.md): the LHDC encoder is GPL-3.0 and libfreeaptx is LGPL-2.1-or-later. OC components retain their upstream metadata and available licenses; publication here does not relicense them.
