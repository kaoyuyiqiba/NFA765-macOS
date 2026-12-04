# Third-party components in the macOS audio experiment

The LHDC transport executable links the following pinned source components.
This experimental compatibility implementation is not endorsed by Savitech.

| Component | Pinned upstream | License / included material |
| --- | --- | --- |
| LHDC encoder and test decoder | bcyj/LHDC_Codes, e11781a89cf7c3dd2afcc1b95464d40ac3293789 | GPL-3.0; complete source and LICENSE in third_party/lhdc_codes; additional notices in that directory |
| Shared codec math / core | bcyj/audio_codec_common, 9863559538437994a50eedd6597bf955eb80e41a | MIT; complete source, LICENSE and embedded attribution in third_party/audio_codec_common |
| Classic aptX encoder | libfreeaptx, source retained in third_party/libfreeaptx | LGPL-2.1-or-later; retain its COPYING and notices |

The exact downloaded archive URLs and SHA-256 hashes are in each new
component's SOURCE.json. The three macOS portability edits to LHDC are recorded
in LHDC-移植说明.md. All source needed to rebuild the linked codec is included;
the local CMake executable is a build tool, not a runtime dependency.

Protocol references are retained under research/lhdc. Android reference files
carry their Apache-2.0 headers; the BlueALSA reference used for codec IDs is
MIT-licensed (arkq/bluez-alsa, 8bac18dbcbe55139d873dc6e8dbaf6ba95de60b8).
The packetization code was written for this adapter. LHDC / LLAC names identify
the compatible formats. See the upstream notices for trademark and patent
context; an open-source license is not a certification of codec conformance.
