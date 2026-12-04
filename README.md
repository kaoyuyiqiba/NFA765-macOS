# NFA765 macOS

Experimental x86_64 macOS Wi-Fi driver for the Qualcomm WCN6855 / NFA765.
Current source version: **0.8.0 DEBUG**.

The backend uses OpenBSD qwx/net80211 with a macOS compatibility layer. A
separate native Airport frontend provides the macOS Wi-Fi menu. SAE uses a
userspace authentication service. This is a development snapshot, not a stable
release or a general-purpose installer.

## Current Status

- Native Wi-Fi connections on 2.4/5 GHz and experimental 6 GHz SAE support.
- HE 80/160 MHz negotiation; PHY rate is not measured network throughput.
- Fixed private MAC, restoring the factory MAC, and initial connection with
  macOS rotating private MAC have passed individual hardware checks.
- macOS chooses private addresses and the rotation schedule. The driver
  serializes firmware address changes, cancels the previous identity's join,
  clears authentication state, and rejects stale completions.
- Actual scheduled rotation to a subsequent address, sleep/wake, repeated
  reconnects and long-term reliability still need validation.
- Sustained bidirectional throughput has unresolved stability/performance
  problems. Do not interpret short ping tests as a stress-test pass.

## Layout

- `network/`: kernel driver, native frontend, authentication service and tests.
- `firmware/`: pinned WCN6855 firmware, license notices and hash manifest.
- `config/`, `scripts/`: firmware pinning and verification.
- `network/distribution/`: historical packaging helpers and documentation.
  Their version-specific instructions are not an installer for 0.8.0.

This repository excludes local EFI configurations, diagnostic logs, credentials,
build caches and previously built test tools. Firmware blobs are included.

## Build

Requires an Intel macOS development environment with Xcode Command Line Tools
and a matching macOS Kernel SDK. This snapshot's native interface ABI was
checked on macOS build **24H32** only. Building on another system does not
establish runtime compatibility.

```sh
cd network
python3 ../scripts/firmware.py verify
zsh scripts/build.sh DEBUG
zsh scripts/build-native.sh
```

Outputs are `network/build/RELEASE/Nfa765Wifi.kext` and
`network/build/NATIVE-RELEASE/Nfa765Airport.kext`. Use the matching pair and keep
the generated dSYM files. DEBUG uses optimization and targeted diagnostics.

Build the separate SAE service when testing 6 GHz authentication:

```sh
python3 scripts/sae_dependencies.py verify
python3 scripts/sae_dependencies.py build
python3 scripts/build-sae.py
```

## Verify

From `network/`:

```sh
zsh scripts/test-compat.sh
sh scripts/test-airport-scan.sh
sh scripts/test-sae-userclient.sh
python3 scripts/check_abi.py
python3 scripts/check_abi.py --userclient
python3 scripts/check_interface_abi.py
python3 scripts/check_output_queue_abi.py
python3 scripts/check_interrupt_abi.py
python3 scripts/check_native_environment.py
python3 scripts/check_symbols.py
```

The development snapshot passed 3944 compatibility checks, 991 authentication
boundary checks, and the native test suites. Offline tests use real production
functions with hardware/framework shims; they cannot prove firmware stability.

Keep a bootable full EFI backup before deployment. Apply new kernel bundles by
rebooting; do not hot-unload an active wireless driver. Installation and service
approval require machine-specific validation.

## Licensing

See [network/NOTICE.md](network/NOTICE.md),
[network/NOTICE.upstream.md](network/NOTICE.upstream.md) and the original file
headers. The macOS bridge/frontend changes are GPL-2.0-only. OpenBSD-derived
files retain their original licenses. SAE dependencies and firmware have
separate licenses included with their sources/blobs. No Windows driver binary
or proprietary Windows firmware extraction is included.
