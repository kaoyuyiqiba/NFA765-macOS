# NFA765 Native Bluetooth Audio: aptX / LHDC

[简体中文](README.md) | **English** | [Repository home](../../README.en.md)

Independent audio extension **0.2.0 experimental**, providing aptX / LHDC outputs through native macOS **System Settings → Sound**, including system volume and mute. Playback has been tested with **NFA765 / WCN6855 + IE 80S BT**, and the user confirmed normal audio.

This is an experimental implementation using private CoreBluetooth interfaces and a classic Bluetooth transport in a user process. **Actual reboot, sleep/wake, long-term stability and other headsets remain unverified.** Hardware results were recorded on **2026-11-06**; hardware tests were not repeated for this documentation update.

## Versions and actual formats

| Component | Version or format |
| --- | --- |
| This audio extension | **0.2.0 experimental** |
| Bluetooth base during audio development | **0.5**, with its own version number |
| aptX HAL / historical automatic-service backup | **0.1.1 / 0.1.2** |
| Classic aptX | **44.1 kHz stereo, 352.8 kbps** |
| LHDC V2 | **44.1 kHz, 24-bit stereo, target 400 kbps, variable bitrate, lossy** |
| Tested platform | Intel x86_64, macOS **15.8.1 / 24H32**, IE 80S BT firmware **0.8.2** |

The module does not modify Wi-Fi, EFI, the base loader, SIP or Apple system binaries. LHDC's 24-bit setting describes the encoder input, not lossless audio or 24 effective bits in the original music. aptX HD / Adaptive / Lossless are unsupported; LHDC V3 / V4 / V5 headset endpoints have not been validated.

## Native interface and audio path

- Pairing and connection handoff use native macOS Bluetooth settings.
- Sound shows **IE 80S BT · aptX** or **IE 80S BT · LHDC**, with native output selection, volume and mute.
- Audio path: CoreAudio → shared PCM queue → encoder in an independent user process → AVDTP / L2CAP → headset.
- The corresponding output is published and selected only after headset configuration is accepted, read back consistently, and the transport heartbeat is live. The system's AAC output is not simply renamed.

During independent transport ownership, Bluetooth settings may show “Not Connected” while Sound playback remains functional. Headset microphone, calls, AVRCP buttons and integrated battery reporting are not implemented. Do not click the native Bluetooth Connect button during playback, as Apple's A2DP profile may compete for the same endpoint.

**Connection automation currently targets the Chinese Sequoia Bluetooth settings layout on the test machine. An English README does not imply that automation supports English System Settings.**

## Build and installation

Requires Intel macOS, Xcode Command Line Tools and Python 3. Building LHDC also requires CMake. Run the following commands from the module directory:

```sh
cd addons/nfa765-audio
```

### First installation of the aptX audio baseline

Use this section for a first installation without an existing automatic service. If the authorized launcher is already installed, do not rebuild or re-sign it merely to upgrade LHDC.

```sh
bash scripts/test.sh
bash scripts/build-tools.sh
bash scripts/test-audio-bridge.sh
bash scripts/build-auto.sh
python3 tests/auto_service_test.py
sudo build/bridge_setup "$(id -u)"
sudo bash scripts/install-hal.sh
sudo bash scripts/install-auto.sh "$(id -un)"
python3 scripts/auto-service.py start
```

Grant **NFA765 aptX Auto** Accessibility, Bluetooth and Automation permissions when requested by macOS. The application waits when permission is missing; it does not bypass TCC. Installing the HAL restarts coreaudiod and briefly interrupts system audio.

### Build and upgrade LHDC

Requires the installed automatic aptX service and a built `build/libfreeaptx.dylib`. For a clean source checkout, complete the baseline build and installation above first.

```sh
/usr/bin/python3 -m pip install --target build/toolchain cmake==3.31.6
bash scripts/build-lhdc.sh
bash scripts/test-lhdc.sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' stop
sudo bash scripts/install-lhdc.sh "$(id -un)"
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' start
```

The installer preserves the original aptX HAL and fixed-signature **NFA765 aptX Auto.app**, backing up the old runtime to `/Library/Application Support/NFA765 aptX/backups/lhdc-DATE/`. The application retains its aptX name to preserve existing permissions; actual codec status comes from the session status and headset configuration readback.

## Automatic connection, status and aptX fallback

After login, the background application waits for the paired headset, negotiates the codec, and selects the native output. A boot LaunchDaemon only prepares shared memory and exits successfully. The startup jobs were installed and ran successfully, but **recovery after an actual reboot has not been tested**.

Check the actual codec and default output:

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' status
```

Select automatic aptX, or restore automatic LHDC:

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' aptx
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' lhdc
```

Run only the selection command you need. The tool stops the old session before starting the selected codec. The preference is stored in `~/Library/Application Support/NFA765 Audio/codec-preference.json`.

Stop the service and keep it disabled across future logins:

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' stop
```

## Validation and known limitations

| Check | Recorded result |
| --- | --- |
| LHDC negotiation | SEID 11, vendor `0x053a`, codec `0x4c32`; configuration `18 11 01` read back consistently |
| Listening test | Approximately 25 seconds of music through the native LHDC default output; the user confirmed normal playback |
| Sustained playback and resume | 90 seconds after pause/resume, no additional underruns during continuous playback, zero queue overruns, worst send lateness approximately 0.582 ms |
| Failure recovery | Native LHDC default output recovered automatically in approximately **56.851 seconds** after transport-process termination; a subsequent 35-second playback completed |
| Music encode/decode | Approximately 23.2 seconds, SNR **45.67 dB**, gain 0.99884, average approximately 382.5 kbps |
| Local checks | Protocol fragmentation/wrap, HAL lifecycle/volume/mute/PCM/clock, six automatic-service tests, and ASan / UBSan for protocol and music |

Original upstream CTest results were **41/43 passing**. Extreme floating-point underflow and an unused LLAC rounding test differ on macOS. A broadband white-noise stress diagnostic measured **16.38 dB SNR**, below its provisional 18 dB target; the music result is not a quality guarantee for all input signals.

Classic L2CAP still uses a legacy **SOCK_STREAM** interface. Per-packet boundaries under arbitrary stream coalescing or fragmentation are not fully guaranteed. Private APIs are OS-version-sensitive. This is neither a vendor-certified implementation nor a stable general-purpose driver.

[Full validation records](research/lhdc/validation.json) · [Automatic recovery record](research/lhdc/automatic-recovery.json) · [Detailed porting notes, Chinese](LHDC-移植说明.md) · [Historical aptX development notes, Chinese](APTX-HISTORY.md)

## Source and licenses

Corresponding encoder source and pinned provenance are included. LHDC comes from `bcyj/LHDC_Codes` (GPL-3.0); `audio_codec_common` uses MIT; libfreeaptx uses LGPL-2.1-or-later. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and each component's LICENSE / COPYING for full terms.

Personal complete EFI backups, pairing keys, test music and local runtime caches are excluded from the repository.
