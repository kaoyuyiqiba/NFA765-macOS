# LHDC 原生声音输出实验版 0.2.0

NFA765 蓝牙基础版本仍为 **0.5**。这是独立音频模块，沿用原生蓝牙配对、
系统声音输出选择、音量和静音。EFI、Wi-Fi、SIP 和 Apple 系统二进制未改。
已安装的 aptX HAL 0.1.1 和固定签名启动器保持原样；0.1.2 自动 aptX 备份保留。

## 本机已验证

- Intel macOS 15.8.1 / 24H32，NFA765 / WCN6855，IE 80S BT 固件 0.8.2。
- 耳机 LHDC V2：SEID 11，vendor `0x053a`，codec `0x4c32`。
  不能把相同版本位误当成 codec `0x4c33` 的 V3，或 `0x4c35` 的 V5。
- 耳机能力 `3d 11 01`，实际选择 `18 11 01`：44.1 kHz、24 位、无分声道扩展。
  SetConfiguration 接受，GetConfiguration 回读一致，Open / Start / Suspend 接受。
- 目标 400 kbps，**可变码率、有损**。24 位表示编码输入位深，不代表无损、
  也不代表源音乐拥有 24 位有效信息。耳机的上限字段约为 500–600 kbps。
- 原生默认输出 **IE 80S BT · LHDC**。真正路径为 CoreAudio → 独立共享队列 →
  LHDC V2 编码 → RTP + LHDC 媒体头 → L2CAP → 耳机。
- 约 25 秒真实音乐通过此输出播放，用户确认“听到了，播放正常”。
- 随后暂停、重播并持续播放 90 秒：持续阶段无新增欠载、队列溢出为 0，
  最大发送延迟约 0.582 ms；两次停止播放各产生一次缓冲尾部欠载。

自动恢复的最新耗时和配置证据见 `research/lhdc/automatic-recovery.json`；
最终验证与日志快照见 `research/lhdc/validation.json`。

## 自动启动与回退

沿用已授权的 **NFA765 aptX Auto.app**，名称保留以维持原来的 macOS 授权。
启动器没有重签名。新后台运行文件选择 LHDC；根启动任务准备 LHDC 的共享内存。
登录后等待耳机连接，连接后自动协商并选择原生 LHDC 输出。

查看实际状态：

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' status
```

切回已经验证的自动 aptX：

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' aptx
```

恢复自动 LHDC：

```sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/select-codec.py' lhdc
```

选择会保存在当前用户的 `~/Library/Application Support/NFA765 Audio/codec-preference.json`，
无需重新授予权限。工具会先停止旧会话，再启动所选编码，避免同一耳机有两个发送者。
不会用 aptX 的声音输出名称冒充 LHDC，也不宣称其他耳机或 V3 / V5 已可用。

## 构建与安装

首先需要现有的 0.1.2 自动 aptX 安装。CMake 只用于构建；首次可在项目目录安装：

```sh
/usr/bin/python3 -m pip install --target build/toolchain cmake==3.31.6
bash scripts/build-lhdc.sh
bash scripts/test-lhdc.sh
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' stop
sudo bash scripts/install-lhdc.sh tia
/usr/bin/python3 '/Library/Application Support/NFA765 aptX/auto-service.py' start
```

安装器保存旧运行目录及管理脚本到
`/Library/Application Support/NFA765 aptX/backups/lhdc-日期/`，
只增加 NfaLhdc.driver、LHDC 初始化任务、传输程序及通用后台脚本。
不运行 build-auto.sh，不替换已授权启动器。

## 移植细节与验证边界

编码器来源及许可证见 THIRD_PARTY_NOTICES.md。完整源代码与固定提交已保留。
上游的三处 macOS 构建修改：

1. common/src/buffer/cirbuf.c：Apple 平台不编译不受支持的 GCC alias 诊断导出。
2. encoder/src/compat/v4/ar_disabled.h：补充缺失的 AR 类型定义头文件。
3. encoder/src/compat/v5/ar_disabled.h：同样补充类型头文件；未启用 AR 效果。

V2 每次编码 512 个立体声采样帧，24 位输入采用 packed little-endian。
编码器状态跨块保留。RTP 为 12 字节，LHDC 媒体头为 2 字节；超过 MTU 的
编码帧分片共享时间戳，RTP 序号和 LHDC 序号逐包递增。时间戳按 PCM 帧推进。
本机 MTU 为 894，单包最多承载 880 字节编码数据。

测试包括能力及错误配置、回读响应、RTP 分片重组、序号与时间戳回绕、
编码解码、独立原生 HAL 的设备名 / UID / 生命周期 / 音量 / 静音 / PCM / 时钟，
以及自动服务偏好选择和恢复节奏。协议与真实音乐编解码均通过 ASan / UBSan。
音乐回解 2000 块（约 23.2 秒）SNR 45.67 dB，增益 0.99884，平均约 382.5 kbps；
测试信号的三种旧版编解码通过，但只有 V2 做了耳机端实测。

上游原始 CTest 为 41/43 通过；极端浮点下溢测试和未使用的 LLAC powf 舍入测试
在 macOS 有差异，详见 native-tests.txt。独立宽带白噪声压力诊断的 SNR 为
16.38 dB，未达该诊断暂定的 18 dB 目标；不能把音乐测试结论泛化为所有输入的音质保证。

经典 L2CAP 仍使用本机可用的 legacy SOCK_STREAM 接口。当前耳机音乐实测正常；
任意流合并 / 分片下的逐包边界保证和其他设备互操作尚未完成。自动启动任务已安装，
**实际重启、睡眠唤醒、长时间稳定性未验证**。这是实验版，不是原厂认证驱动。
