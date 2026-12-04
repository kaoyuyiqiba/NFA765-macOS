# NFA765 networking port notices

This fork adapts the GPL-2.0-only macOS compatibility bridge, adapter and HeliPort
user client from f0xeri/qwz-macos at the commit recorded in
`config/macos-bridge-source.json`. `NOTICE.upstream.md` preserves its original notices
and explains the original project; its WCN7850 and native Airport sections describe
that project, not this NFA765 build.

The backend here is OpenBSD **qwx**, derived from Linux ath11k, with OpenBSD net80211.
The pinned revision and every original file hash are in `config/openbsd-lock.json`.
All original source copyright/license headers are retained. Changes to those files
remain under their original licenses. Changes to the macOS bridge/frontend are GPL-2.0-only.
The GPL source and corresponding build scripts accompany the binary.

This product includes software developed by Jonathan Stone and Jason R. Thorpe for the NetBSD Project.
This product includes software developed by Charles Hannum.

HeliPort's protocol is reproduced under its BSD-3-Clause license; see `kext/heliport.h`.
0.4.0 adds a native IO80211/Airport frontend adapted from the same pinned
qwz-macos commit, using the Sequoia headers of laobamac/itlwm at
738d4c61b5a64433b27c1ab09dba94916ab77d8d. See airport/CREDITS,
airport/abi/UPSTREAM, airport/abi/LICENSE and config/native-source.json.
Apple-origin interface declarations in airport/abi retain their APSL notices.

WCN6855 firmware is unmodified, separately licensed Qualcomm firmware from linux-firmware,
pinned at `c822cbbb14ce5b8ee1f27346220640ac350bbf34`. The firmware manifest, WHENCE,
`LICENSE.QualcommAtheros_ath10k` and all Notice.txt files are included in the kext's
Resources/firmware directory. GPL does not apply to the firmware blobs.
Apple SDK headers are build dependencies and are not part of this source archive;
`scripts/prepare_sdk.py` generates a local ABI overlay from the installed SDK.

The separate userspace SAE development library in auth/ uses BSD-3-Clause
wrapper, worker, wire definitions and the newly authored portable broker/MPDU codec
(listed in auth/LICENSE), unmodified BSD-licensed hostap 2.11 sources,
and OpenSSL 3.5.9 under Apache-2.0. See auth/LICENSE and the respective vendor
LICENSE/README files. This library is not linked into the GPL kernel bundles.
The policy header and existing native/kernel adaptations remain GPL-2.0-only.
The new portable broker and MPDU codec are BSD-3-Clause and are also linked into
offline userspace tests. They do not copy GPL-only Linux implementation code.
