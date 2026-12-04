# NFA765 macOS Wi-Fi 与蓝牙音频

**简体中文** | [English](README.en.md)

当前版本 **0.8.0**，面向高通 **NFA765 / WCN6855** 的实验性 macOS 无线驱动。包含 Wi-Fi 源码与固件、独立 aptX / LHDC 蓝牙音频模块，以及本机 OpenCore 脱敏配置。

## 项目入口与版本

| 部分 | 版本 | 说明 |
| --- | --- | --- |
| Wi-Fi 驱动 | **0.8.0** | 原生 Wi-Fi 菜单、Nfa765Wifi / Nfa765Airport；[下载](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0) |
| aptX / LHDC 音频扩展 | **0.2.0 experimental** | [中文说明](addons/nfa765-audio/README.md) · [English](addons/nfa765-audio/README.en.md) |
| 蓝牙基础 | **0.5（音频开发时的历史基础版本）** | 独立于 Wi-Fi 和音频扩展版本；仓库 OC 组件记录见下表 |
| OpenCore 参考配置 | **1.0.8** | [脱敏说明](OpenCore/README.md)，仅供本机配置参考 |

## 原生蓝牙音频扩展（独立实验版）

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

## 系统与构建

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

## 硬件配置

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

## 功能与限制

- 提供原生 Wi-Fi 菜单，已有 2.4/5 GHz 扫描连接路径；6 GHz SAE 为实验性支持。
- HE 80/160 MHz 协商，**不宣称支持 320 MHz**。PHY 速率不是实际下载速度。
- 固定私有地址首次连接、一次断开重连、关闭恢复出厂地址，均分别通过单次实机检查。
- 轮换模式首次新私有地址连接通过，系统配置为 rotating，Mac/AP 地址一致，认证、DHCP 和短时 ping 正常。
- macOS 负责生成地址与轮换周期，驱动串行应用换址、清空旧身份认证并拒绝过期完成事件。
- **到期换到下一地址、睡眠唤醒、跨硬件兼容与长期稳定性尚未验证。**
- **持续双向满载的性能与稳定性问题仍未解决**，不能用短时 ping 作为压测通过结论。

底层基于 OpenBSD qwx/net80211 和 macOS 兼容层；独立 Airport 前端接入系统菜单，用户态 SAE 服务负责认证。

## 下载与 OC

[v0.8.0 发布页](https://github.com/kaoyuyiqiba/NFA765-macOS/releases/tag/v0.8.0)：

- `NFA765-0.8.0-macOS15.8.1-24H32-DEBUG.zip`：双驱动、固件、工具、SAE 服务与中文说明。
- `NFA765-0.8.0-Symbols.zip`：对应 dSYM。
- `OpenCore-1.0.8-Q1LR-MI50-NFA765-Sanitized.zip`：当前本机 OC 脱敏副本。
- `SHA256SUMS.txt`：附件校验值；源码可使用 GitHub 自动源码下载或克隆。

[OpenCore 中文说明](OpenCore/README.md)包含脱敏范围和部署要求，组件见 `OpenCore/组件清单.json`。
本包去除机器身份、历史备份与其他系统启动文件；保留当前启用状态。它是参考配置，不是通用 EFI，也不能代替个人完整恢复备份。
其他机器必须重新生成 SMBIOS 身份并调整 USB、ACPI、CPU、显卡及设备路径。

## 编译与检查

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

## 许可证

见 [NOTICE](network/NOTICE.md)、[上游说明](network/NOTICE.upstream.md)及原文件版权。
Wi-Fi macOS 桥接/前端修改为 GPL-2.0-only；OpenBSD、SAE 依赖和固件保留各自许可证。
音频模块另见 [第三方许可](addons/nfa765-audio/THIRD_PARTY_NOTICES.md)：LHDC 编码器为 GPL-3.0，libfreeaptx 为 LGPL-2.1-or-later。
不包含 Windows 驱动或从 Windows 私有驱动提取的固件。
OC 第三方组件保留原元数据与可用许可证，不因本仓库发布而改变许可。
