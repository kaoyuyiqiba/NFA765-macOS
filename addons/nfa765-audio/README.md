# NFA765 原生蓝牙音频：aptX / LHDC

**简体中文** | [English](README.en.md) | [返回仓库首页](../../README.md)

独立音频模块 **0.2.0 experimental**，在 Intel macOS 上通过原生“系统设置 → 声音”提供 aptX / LHDC 输出，支持系统音量与静音。已在 **NFA765 / WCN6855 + IE 80S BT** 上实测播放，用户确认声音正常。

这是实验实现，依赖当前系统的私有 CoreBluetooth 接口与经典蓝牙用户态通道。**实际重启、睡眠唤醒、长期稳定性和其他耳机尚未验证。** 实机记录来自 **2026-11-06**，本次文档更新没有重新做实机测试。

## 版本与实际格式

| 部分 | 版本或格式 |
| --- | --- |
| 本音频扩展 | **0.2.0 experimental** |
| 音频开发时的蓝牙基础版本 | **0.5**，保持独立版本号 |
| aptX HAL / 自动版历史备份 | **0.1.1 / 0.1.2** |
| Classic aptX | **44.1 kHz，立体声，352.8 kbps** |
| LHDC V2 | **44.1 kHz，24 位立体声，目标 400 kbps，可变码率、有损** |
| 已验证平台 | Intel x86_64，macOS **15.8.1 / 24H32**，IE 80S BT 固件 **0.8.2** |

本模块不修改 Wi-Fi、EFI、基础 loader、SIP 或 Apple 系统二进制。24 位表示 LHDC 编码输入位深，不代表无损或源音乐具有 24 位有效信息。不支持 aptX HD / Adaptive / Lossless；尚未验证 LHDC V3 / V4 / V5 耳机端点。

## 原生界面与音频路径

- 配对与连接交接使用 macOS 原生蓝牙设置。
- 声音中显示 **IE 80S BT · aptX** 或 **IE 80S BT · LHDC**，提供原生输出选择、音量和静音。
- 路径：CoreAudio → 共享 PCM 队列 → 独立用户进程编码 → AVDTP / L2CAP → 耳机。
- 耳机接受配置且回读一致、传输心跳有效后，才发布和选择相应输出；不是将系统 AAC 输出改名。

独立通道接管期间，蓝牙设置可能显示“未连接”，而声音输出仍正常播放。耳机麦克风、通话、AVRCP 按键与电量整合尚未实现；播放时不要再次点击原生蓝牙“连接”，以免原生 A2DP 争用端点。

**连接自动化当前适配本机中文 Sequoia 蓝牙设置。英文文档不代表英文系统设置的自动化已经适配。**

## 构建与安装

需要 Intel macOS、Xcode Command Line Tools、Python 3；LHDC 构建还需要 CMake。以下命令从本模块目录执行：

```sh
cd addons/nfa765-audio
```

### 首次安装 aptX 基础音频模块

仅首次安装或没有现有自动服务时运行；已有已授权启动器时，升级 LHDC 不应重建或重签名启动器。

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

按系统要求授予 **NFA765 aptX Auto** 辅助功能、蓝牙和自动化权限。程序不绕过 TCC；未授权时等待。安装 HAL 会重载 coreaudiod，短暂中断系统音频。

### 构建并升级 LHDC

需要已安装的自动 aptX 服务和已构建的 `build/libfreeaptx.dylib`。从干净源码开始时，先完成上面的基础构建与安装。

```sh
/usr/bin/python3 -m pip install --target build/toolchain cmake==3.31.6
bash scripts/build-lhdc.sh
bash scripts/test-lhdc.sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' stop
sudo bash scripts/install-lhdc.sh "$(id -un)"
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' start
```

安装器保留原 aptX HAL 与固定签名的 **NFA765 aptX Auto.app**，将旧运行目录保存到 `/Library/Application Support/NFA765 aptX/backups/lhdc-日期/`。应用仍保留 aptX 名称以维持原有授权，实际编码以状态和配置回读为准。

## 自动连接、状态与 aptX 回退

登录后后台等待已配对耳机，连接后自动协商并选择原生输出；初始化 LaunchDaemon 只准备共享内存，成功后退出。启动任务已安装并运行成功，**实际开机恢复仍未实测**。

查看实际编码和默认输出：

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' status
```

切回自动 aptX，或恢复自动 LHDC：

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' aptx
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' lhdc
```

两条选择命令按需运行其中一条；工具会停止旧会话，再启动所选编码。偏好保存于 `~/Library/Application Support/NFA765 Audio/codec-preference.json`。

停止并持久禁用自动服务：

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' stop
```

## 验证结果与已知限制

| 检查 | 记录结果 |
| --- | --- |
| LHDC 协商 | SEID 11，vendor `0x053a`，codec `0x4c32`；配置 `18 11 01` 回读一致 |
| 实际听感 | 原生 LHDC 默认输出播放约 25 秒音乐，用户确认正常 |
| 持续播放与重播 | 暂停后重播 90 秒，无持续阶段新增欠载，0 队列溢出，最大发送延迟约 0.582 ms |
| 异常恢复 | 终止传输进程后约 **56.851 秒**自动恢复 LHDC 默认输出；随后播放 35 秒完成 |
| 音乐编码回解 | 约 23.2 秒，SNR **45.67 dB**，增益 0.99884，平均约 382.5 kbps |
| 本地检查 | 协议分片与回绕、HAL 生命周期/音量/静音/PCM/时钟、6 项自动服务测试，以及协议和音乐 ASan / UBSan |

上游 CTest **41/43** 通过；极端下溢和未使用的 LLAC 舍入测试存在 macOS 差异。白噪声压力诊断 SNR **16.38 dB**，未达暂定的 18 dB 目标；不能将音乐结果推广为所有输入的音质保证。

经典 L2CAP 仍使用 legacy **SOCK_STREAM**，任意流合并或分片下的逐包边界保证未完成。私有 API 对系统版本敏感，本模块不是原厂认证或稳定通用驱动。

[完整验证记录](research/lhdc/validation.json) · [自动恢复记录](research/lhdc/automatic-recovery.json) · [移植细节与限制](LHDC-移植说明.md) · [历史 aptX 开发记录](APTX-HISTORY.md)

## 源码与许可证

对应编码器源码及固定提交信息随模块保留。LHDC 来自 `bcyj/LHDC_Codes`（GPL-3.0），公共数学依赖 `audio_codec_common` 为 MIT，libfreeaptx 为 LGPL-2.1-or-later；完整说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 和各组件的 LICENSE / COPYING。

仓库不包含个人完整 EFI 备份、配对密钥、测试歌曲或本机运行缓存。
