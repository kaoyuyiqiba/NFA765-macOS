# NFA765 macOS · Wi-Fi & Bluetooth

[简体中文](#简体中文) | [English](#english) | [English-only view](README.en.md)

高通 NFA765 / WCN6855 的 macOS Wi-Fi、蓝牙及 aptX / LHDC 原生音频支持。

macOS Wi-Fi, Bluetooth and native aptX / LHDC audio support for Qualcomm NFA765 / WCN6855.

## 简体中文

面向 **Qualcomm NFA765 / WCN6855** 的实验性 macOS 无线支持，统一介绍原生 Wi-Fi 菜单、蓝牙配对和 aptX / LHDC 声音输出。仓库包含 Wi-Fi 源码与固件、蓝牙音频扩展和本机 OpenCore 脱敏参考配置。

### 功能、版本与使用入口

| 功能 | 版本 / 格式 | 支持与入口 |
| --- | --- | --- |
| Wi-Fi 网络 | **0.8.0** | 原生菜单、2.4/5 GHz、实验性 6 GHz SAE、HE 80/160 MHz；[整合包下载](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0-unified) |
| 蓝牙配对与连接 | 音频开发历史基础 **0.5** | macOS 原生蓝牙设置；OC 配置另记录 Nfa765Bluetooth **0.1.0**，属于不同版本口径 |
| Classic aptX 音频 | 扩展 **0.2.0 experimental**；44.1 kHz 立体声，352.8 kbps | 原生声音输出、音量、静音；[安装与自动连接](addons/nfa765-audio/README.md) |
| LHDC V2 音频 | 同一扩展 **0.2.0 experimental**；44.1 kHz / 24 位，目标 400 kbps 可变码率 | IE 80S BT 实测播放；[验证与 aptX 回退](addons/nfa765-audio/LHDC-移植说明.md) |
| OpenCore 参考配置 | **1.0.8** | [本机脱敏配置](OpenCore/README.md)，需要按硬件调整 |

Wi-Fi、蓝牙基础和音频扩展分别管理版本。整合到同一仓库与首页不表示所有组件使用同一版本号；音频扩展不替换 Wi-Fi 驱动或 EFI。

### 功能与验证

#### Wi-Fi

- 提供原生 Wi-Fi 菜单，已有 2.4/5 GHz 扫描连接路径；6 GHz SAE 为实验性支持。
- HE 80/160 MHz 协商，**不宣称支持 320 MHz**。PHY 速率不是实际下载速度。
- 固定私有地址首次连接、一次断开重连、关闭恢复出厂地址，均分别通过单次实机检查。
- 轮换模式首次新私有地址连接通过，系统配置为 rotating，Mac/AP 地址一致，认证、DHCP 和短时 ping 正常。
- macOS 负责生成地址与轮换周期，驱动串行应用换址、清空旧身份认证并拒绝过期完成事件。
- **到期换到下一地址、睡眠唤醒、跨硬件兼容与长期稳定性尚未验证。**
- **持续双向满载的性能与稳定性问题仍未解决**，不能用短时 ping 作为压测通过结论。

底层基于 OpenBSD qwx/net80211 和 macOS 兼容层；独立 Airport 前端接入系统菜单，用户态 SAE 服务负责认证。

#### 蓝牙与原生音频

[aptX / LHDC 音频模块](addons/nfa765-audio/README.md)独立于 Wi-Fi 0.8.0，
音频扩展版本为 **0.2.0 experimental**，历史蓝牙基础版本记录为 **0.5**。
它不替换仓库中的 Wi-Fi 驱动或 OpenCore 配置。

- 保留 macOS 原生配对与声音选择、音量和静音，提供独立 aptX / LHDC 输出。
- 已在 IE 80S BT 上验证 Classic aptX，以及 **LHDC V2、44.1 kHz / 24 位立体声、目标 400 kbps 可变码率**；用户确认音乐正常。
- LHDC 90 秒播放、暂停重播与传输进程中断后自动恢复通过；测试记录来自 2026-11-06，未在本次上传时重做实机测试。
- **实际重启、睡眠唤醒、长期稳定性和其他耳机未验证**，仍使用实验性的经典蓝牙用户态通道。

[安装、构建、自动连接与 aptX 回退](addons/nfa765-audio/LHDC-移植说明.md) ·
[第三方许可](addons/nfa765-audio/THIRD_PARTY_NOTICES.md) ·
[验证记录](addons/nfa765-audio/research/lhdc/validation.json)

Classic aptX 为 **44.1 kHz 立体声、352.8 kbps**；LHDC 的 24 位表示编码输入位深，不代表无损。aptX HD / Adaptive / Lossless 未实现，LHDC V3 / V4 / V5 耳机端点未验证。

蓝牙接管期间，设置可能显示耳机“未连接”，但原生声音输出仍可播放。耳机麦克风、通话、AVRCP 按键和电量整合尚未实现。连接自动化目前适配本机**中文 Sequoia 设置界面**；英文文档不代表英文系统设置自动化已适配。

### 系统与构建

| 项目 | 当前实测环境 |
| --- | --- |
| 系统 | macOS Sequoia **15.8.1** |
| 系统构建号 | **24H32** |
| 内核 | Darwin **24.6.0** |
| 架构 | Intel **x86_64**，非 Apple Silicon |
| OpenCore | **1.0.8** |
| SMBIOS | **iMacPro1,1**，为 OC 模拟机型 |
| 驱动 | Nfa765Wifi + Nfa765Airport，均为 **0.8.0** |
| 实际构建 | **优化 DEBUG**：`-O2 -g`，保留定向诊断与符号 |

GitHub Release 是下载发布页，不表示驱动已改成无日志 RELEASE 或已达到稳定版。
原生 IO80211/Skywalk ABI 仅核对过 **24H32**；其他系统版本、构建号与架构未验证。

### 硬件配置

| 部件 | 本机配置 |
| --- | --- |
| CPU | **Intel Q1LR**，用户确认；系统显示 Genuine Intel 0000，有 CPUID 伪装，不能据此推断零售型号 |
| 主板 | **型号尚未确认**；ACPI、USB 映射与 PCI 路径均为本机配置 |
| 内存 | **16 GB DDR4**，2 × 8 GB，系统报告 **2667 MHz**，King Tiger Technology |
| 独显 | **AMD Radeon Instinct MI50 / Vega 20，16 GB**，Radeon VII 兼容配置，device-id `0x66a1` |
| 核显 | 当前用 `-wegnoigpu` 禁用，未验证核显加速 |
| 无线网卡 | **Qualcomm NFA765 / WCN6855**；原 DW1560 已更换 |
| 有线网卡 | **Realtek RTL8168H/8111H 千兆**，RealtekRTL8111 驱动 |
| NVMe | **Samsung PM961 系列，MZVLW1T0HMLH-000H1，约 1 TB** |
| 显示器 | **Acer B286HK**，3840 × 2160、60 Hz，DisplayPort，使用 HiDPI 缩放 |
| 音频 | AppleALC，当前 `alcid=12`；音频芯片型号尚未单独确认 |
| 蓝牙 | OC 另含 **Nfa765Bluetooth 0.1.0**，不属于 Wi-Fi 0.8.0 的版本号与验证范围 |

系统核心数受拓扑驱动和伪装影响，不作为 Q1LR 的原始规格。

### 下载、安装与配置

#### Wi-Fi 与 OpenCore

[Wi-Fi + 蓝牙 + OC 整合预发布](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0-unified)：

- `NFA765-0.8.0-WiFi-Bluetooth-OC-macOS15.8.1.zip`：Wi-Fi 双驱动与 SAE、蓝牙组件与初始化脚本、aptX/LHDC 音频模块、脱敏 OC、完整源码及中英文说明。
- `NFA765-0.8.0-Symbols.zip`：Wi-Fi 双驱动对应 dSYM。
- `SHA256SUMS.txt`：附件校验；包内另有逐文件哈希。
- [整合版中英文发布说明](发布说明-0.8.0-unified.md)：组件版本、使用方式与验证限制。

[OpenCore 中文说明](OpenCore/README.md)包含脱敏范围和部署要求，组件见 `OpenCore/组件清单.json`。
本包去除机器身份、历史备份与其他系统启动文件；保留当前启用状态。它是参考配置，不是通用 EFI，也不能代替个人完整恢复备份。
其他机器必须重新生成 SMBIOS 身份并调整 USB、ACPI、CPU、显卡及设备路径。

#### 蓝牙与 aptX / LHDC

[音频模块源码与安装说明](addons/nfa765-audio/README.md)包含首次 aptX 基础安装、LHDC 升级与权限设置。新整合包已包含音频模块的源码和预构建安装文件。

已安装自动服务后，查看实际编码及默认输出：

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' status
```

按需运行以下一条命令选择自动连接偏好，工具会先停止旧会话再启动所选编码：

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' aptx
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' lhdc
```

安装音频模块会增加独立 HAL 和用户态服务；升级时保留已授权启动器的签名。详细前置条件、首次授权与构建步骤见[音频模块文档](addons/nfa765-audio/README.md)。

### 构建与检查

#### Wi-Fi

需要 Intel macOS、Xcode Command Line Tools 及匹配的 Kernel SDK。在仓库根目录：

```sh
cd network
python3 ../scripts/firmware.py verify
zsh scripts/test-compat.sh
sh scripts/test-airport-scan.sh
sh scripts/test-sae-userclient.sh
zsh scripts/build.sh DEBUG
zsh scripts/build-native.sh
```

输出位于 `network/build/RELEASE/Nfa765Wifi.kext` 与 `network/build/NATIVE-RELEASE/Nfa765Airport.kext`。
目录中的 RELEASE 不改变本版优化 DEBUG 构建属性，两个驱动必须配套。

单独构建 SAE 服务：

```sh
python3 scripts/sae_dependencies.py verify
python3 scripts/sae_dependencies.py build
python3 scripts/build-sae.py
```

兼容检查 **3944 项**、认证检查 **991 项**均 0 失败；原生回归、签名、内核符号供应者与 ABI 检查通过。
测试使用生产函数与硬件边界模拟，不能证明实机长期稳定。部署前备份完整 EFI，手动重启应用驱动，不热卸载联网中的内核驱动。
`network/distribution/`保留历史文档，本 README 和当前 Release 说明优先。

#### 蓝牙音频

[音频构建与测试](addons/nfa765-audio/README.md)包括协议分片与序号回绕、HAL 生命周期/音量/静音/PCM/时钟，以及六项自动服务检查。协议与音乐编解码通过 ASan / UBSan。上游 CTest **41/43** 通过；白噪声诊断 SNR **16.38 dB**，未达暂定的 18 dB 目标。请结合[完整验证记录](addons/nfa765-audio/research/lhdc/validation.json)评估，不能以短时音乐听感代替稳定性或所有输入的音质验证。

### 许可证

见 [NOTICE](network/NOTICE.md)、[上游说明](network/NOTICE.upstream.md)及原文件版权。
Wi-Fi macOS 桥接/前端修改为 GPL-2.0-only；OpenBSD、SAE 依赖和固件保留各自许可证。
音频模块另见 [第三方许可](addons/nfa765-audio/THIRD_PARTY_NOTICES.md)：LHDC 编码器为 GPL-3.0，libfreeaptx 为 LGPL-2.1-or-later。
不包含 Windows `.sys` 驱动。Wi-Fi 固件保留原来源；蓝牙加载器嵌入用户提供 Windows 包中的原始 DFU 资源，来源与哈希见 [蓝牙源码说明](bluetooth/reference/SOURCES.md)，不得将其误标为开源 Linux 固件。
OC 第三方组件保留原元数据与可用许可证，不因本仓库发布而改变许可。

---

## English

Experimental macOS wireless support for **Qualcomm NFA765 / WCN6855**, bringing native Wi-Fi menus, Bluetooth pairing and aptX / LHDC Sound outputs together in one project overview. This repository contains Wi-Fi source and firmware, the Bluetooth audio extension, and a sanitized OpenCore reference from the test machine.

### Features, versions and entry points

| Feature | Version / format | Support and entry point |
| --- | --- | --- |
| Wi-Fi networking | **0.8.0** | Native menu, 2.4/5 GHz, experimental 6 GHz SAE, HE 80/160 MHz; [combined package](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0-unified) |
| Bluetooth pairing and connection | Historical audio-development baseline **0.5** | Native macOS Bluetooth settings; OC separately records Nfa765Bluetooth **0.1.0**, a different version reference |
| Classic aptX audio | Extension **0.2.0 experimental**; 44.1 kHz stereo, 352.8 kbps | Native Sound output, volume and mute; [installation and automatic connection](addons/nfa765-audio/README.en.md) |
| LHDC V2 audio | Same extension **0.2.0 experimental**; 44.1 kHz / 24-bit, target 400 kbps variable bitrate | Tested with IE 80S BT; [validation and aptX fallback](addons/nfa765-audio/README.en.md) |
| OpenCore reference | **1.0.8** | [Sanitized machine-specific configuration, Chinese](OpenCore/README.md); hardware adaptation required |

Wi-Fi, the Bluetooth base and the audio extension have separate version numbers. A unified repository and homepage do not make them one driver version; the audio extension does not replace the Wi-Fi drivers or EFI.

### Features and validation

#### Wi-Fi

- Native Wi-Fi menu and 2.4/5 GHz scanning/connection paths; 6 GHz SAE is experimental.
- HE 80/160 MHz negotiation; **no claim of 320 MHz support**. PHY rate is not download throughput.
- One hardware check each passed for initial fixed private address connection, disconnect/reconnect, and returning to the factory address when private addressing was disabled.
- Initial connection with a new rotating private address passed: macOS reported rotating mode, Mac/AP addresses agreed, authentication and DHCP succeeded, and a short ping test passed.
- macOS generates addresses and controls the rotation schedule. The driver serializes address changes, clears authentication state from the old identity, and rejects stale completion events.
- **The next scheduled address rotation, sleep/wake, cross-hardware compatibility and long-term stability remain unverified.**
- **Performance and stability under sustained simultaneous upload/download remain unresolved.** Short ping tests do not establish load-test success.

The implementation uses OpenBSD qwx/net80211 with a macOS compatibility layer, a separate Airport frontend for the system menu, and a user-space SAE authentication service.

#### Bluetooth and native audio

The [aptX / LHDC audio module](addons/nfa765-audio/README.en.md) is independent of Wi-Fi 0.8.0. Its version is **0.2.0 experimental**; the Bluetooth baseline used during development remains **0.5**. It does not replace the repository's Wi-Fi drivers or OpenCore configuration.

- Uses native macOS pairing and Sound output selection, volume and mute, with separate aptX / LHDC output devices.
- Tested with IE 80S BT: Classic aptX and **LHDC V2, 44.1 kHz / 24-bit stereo, target 400 kbps variable bitrate**. The user confirmed normal music playback.
- LHDC passed 90 seconds of playback, pause/resume, and automatic recovery after the transport process was terminated. These hardware results were recorded on **2026-11-06**; hardware tests were not repeated for this upload.
- **Actual reboot, sleep/wake, long-term stability and other headsets remain untested.** The implementation uses an experimental classic Bluetooth transport in a user process.

[Build, installation, automatic connection and aptX fallback](addons/nfa765-audio/README.en.md) · [Third-party notices](addons/nfa765-audio/THIRD_PARTY_NOTICES.md) · [Validation records](addons/nfa765-audio/research/lhdc/validation.json)

Classic aptX uses **44.1 kHz stereo at 352.8 kbps**. LHDC's 24-bit setting describes encoder input depth, not lossless audio. aptX HD / Adaptive / Lossless are not implemented; LHDC V3 / V4 / V5 headset endpoints remain unverified.

During transport handoff, Bluetooth settings may report “Not Connected” while native Sound playback remains functional. Headset microphone, calls, AVRCP buttons and integrated battery reporting are not implemented. Connection automation currently targets the test machine's **Chinese Sequoia settings layout**; English documentation does not imply English System Settings automation support.

### Tested system and build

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

### Test hardware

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

### Downloads, installation and configuration

#### Wi-Fi and OpenCore

[Combined Wi-Fi + Bluetooth + OC prerelease](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0-unified):

- `NFA765-0.8.0-WiFi-Bluetooth-OC-macOS15.8.1.zip`: both Wi-Fi drivers and SAE, Bluetooth components and preference script, aptX/LHDC audio, sanitized OC, complete source and Chinese/English instructions.
- `NFA765-0.8.0-Symbols.zip`: dSYM files matching the Wi-Fi drivers.
- `SHA256SUMS.txt`: asset checksums; per-file hashes are also included inside the package.
- [Bilingual combined-release notes](发布说明-0.8.0-unified.md): component versions, deployment and validation limits.

The audio source is in [`addons/nfa765-audio`](addons/nfa765-audio/README.en.md); the combined download includes its prebuilt installation files under `Audio/`.

[OpenCore documentation, Chinese](OpenCore/README.md) describes sanitization and deployment requirements; see the [component inventory](OpenCore/组件清单.json). The reference removes machine identities, old backups and other OS boot files, retaining the recorded enabled-component state. It is machine-specific, not a universal EFI or a substitute for a complete personal recovery backup. Other machines must generate their own SMBIOS identities and adapt USB, ACPI, CPU, GPU and device paths.

#### Bluetooth and aptX / LHDC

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

### Build and checks

#### Wi-Fi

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

#### Bluetooth audio

[Audio build and tests](addons/nfa765-audio/README.en.md) cover protocol fragmentation and sequence wrap, HAL lifecycle/volume/mute/PCM/clock, and six automatic-service checks. Protocol and music encode/decode passed ASan / UBSan. Upstream CTest was **41/43 passing**; the white-noise diagnostic measured **16.38 dB SNR**, below its provisional 18 dB target. Consult the [full validation records](addons/nfa765-audio/research/lhdc/validation.json); short listening tests do not establish stability or quality for all input signals.

### Licenses

See [NOTICE](network/NOTICE.md), [upstream notices](network/NOTICE.upstream.md) and individual file copyrights. Wi-Fi macOS bridge/frontend changes are GPL-2.0-only; OpenBSD code, SAE dependencies and firmware retain their own licenses. Windows `.sys` drivers are not included. Wi-Fi firmware retains its original provenance. The Bluetooth loader embeds original DFU resources from the user-supplied Windows package; see [Bluetooth source provenance and hashes](bluetooth/reference/SOURCES.md). These resources are not represented as open-source Linux firmware.

The audio module has separate [third-party notices](addons/nfa765-audio/THIRD_PARTY_NOTICES.md): the LHDC encoder is GPL-3.0 and libfreeaptx is LGPL-2.1-or-later. OC components retain their upstream metadata and available licenses; publication here does not relicense them.
