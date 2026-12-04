# NFA765 aptX / LHDC 原生声音输出实验模块

独立音频模块 **0.2.0 experimental** 增加 LHDC V2，原 aptX HAL 保留 0.1.1，0.1.2 自动版备份保留。NFA765 蓝牙基础版本仍为 **0.5**，本模块不改 EFI、基础 loader、Wi-Fi、SIP 或 Apple 系统二进制。

LHDC 已通过耳机配置回读、原生默认输出音乐播放，用户确认声音正常；目标 400 kbps、44.1 kHz / 24 位立体声。安装、自动连接、回退和验证边界见 [LHDC-移植说明.md](LHDC-移植说明.md)。以下为仍可回退使用的 aptX 实现记录。

## aptX 已取得的实机结果

测试环境：Intel macOS 15.8.1 (24H32)，NFA765/WCN6855，IE 80S BT 固件 0.8.2。

- 耳机 Classic aptX 端点为 **SEID 5**，vendor `0x0000004f`、codec `0x0001`，支持 44.1/48 kHz stereo。
- 已实测 `SetConfiguration` 接受、`GetConfiguration` 回读一致，以及 `Open → Start → 媒体发送 → Suspend → Abort`。
- 已发送约四秒 raw Classic aptX；用户确认左耳、右耳、双耳提示音正常。
- 已安装独立 AudioServerPlugIn，原生“系统设置 → 声音”可选择 **IE 80S BT · aptX**，支持原生音量、静音。
- 已将该设备设为默认输出，由 macOS 自带 `afplay` 播放 PCM 文件，通过 CoreAudio → 共享队列 → 持续编码器 → L2CAP → 耳机；用户再次确认左右声道正常。
- 当前原生输出格式为 **44.1 kHz、立体声、Classic aptX 352.8 kbps**。不支持 aptX HD / Adaptive / Lossless。
- 新版 StartIO 握手实测：90 秒持续 PCM、暂停后重播提示音、再暂停后播放约 60 秒音乐均完成，用户确认音乐“听得清，播放正常”。无队列溢出，最大发送延迟约 **0.206 ms**；三个 underrun 均出现在三次停止播放的缓冲尾部，持续播放阶段为 0。证据为 `research/native-bridge-20261106-094320.txt`。这仍是有限时长验证。

这是能实际播放的实验实现，尚不能作为稳定日用驱动发布。短时听感通过不代表长时间播放、睡眠唤醒及重连已经可靠。早期测试遇到写入延迟和暂停后重播背压；目前增加了独立媒体线程、Mach 时间约束调度、绝对发送时钟、非阻塞写入及有时限的背压重试、PCM 预缓冲、传输心跳与掉线移除设备。空闲时 Suspend；HAL 的 StartIO 等待远端接受 Start 后才返回，避免在通道未就绪时提前生成 PCM。StartIO 按 SDK 约定可等待硬件；实时 DoIOOperation 不等待、不加锁。

## 原生界面的范围

配对和连接交接使用 macOS 原生蓝牙设置，音频输出、音量、静音使用原生声音界面；没有自制声音界面。

macOS 自带 bluetoothd / BTAudioHALPlugin 没有本机可用的 Classic aptX 编码选择分支。因此这里提供**独立原生 CoreAudio 输出设备**，由用户进程负责 AVDTP 和媒体传输；没有把 Apple 原有的 AAC 输出改名为 aptX。

连接期间原生 HFP/AVRCP/A2DP profile 会交给独立通道，蓝牙设置可能显示耳机“未连接”，而声音中的 aptX 输出仍能实际播放。这是当前限制。耳机麦克风、通话、AVRCP 按键、电量整合尚未实现；登录后自动连接由独立后台应用提供，睡眠恢复尚未实测。不要在 aptX 播放中重新点原生蓝牙“连接”，以免启动 Apple A2DP 争用端点。

## 构建与测试

需要 macOS、Xcode Command Line Tools 和 Python 3。未验证其他系统版本或 Apple Silicon。

```sh
bash scripts/test.sh
bash scripts/sanitize.sh
bash scripts/build-tools.sh
bash scripts/test-audio-bridge.sh
```

`test-audio-bridge.sh` 测试 ring wrap、上下界、增益、NaN、心跳、跨进程序列、单消费者锁、持续编码状态，以及在隔离进程加载同一 HAL 源码验证格式、Start/Stop、音量/静音、时钟、PCM 数据、连接丢失后的设备移除及 StartIO 等待远端就绪。测试使用独立共享内存名称，不接触实际播放队列；`SANITIZE=1 bash scripts/test-audio-bridge.sh` 运行 ASan/UBSan 验证（先构建 `build-sanitized/libfreeaptx.dylib`）。

编码器 AudioComponent/AudioConverter 接口支持 44.1/48 kHz 24-bit LE stereo；实际 HAL 固定 44.1 kHz float32 stereo。Classic aptX 每四个立体声 PCM 帧输出四字节；持续输出目前使用 880 bytes（约 19.955 ms）的媒体块，受远端 MTU 限制，无 RTP/SBC/LATM 头。独立四秒提示音探针原先使用 440-byte 块。

## 安装和运行

构建、隔离测试通过后，首次安装 HAL，再安装自动服务：

```sh
bash scripts/build-tools.sh
bash scripts/build-auto.sh
python3 tests/auto_service_test.py
sudo build/bridge_setup "$(id -u)"
sudo bash scripts/install-hal.sh
sudo bash scripts/install-auto.sh "$(id -un)"
python3 scripts/auto-service.py start
```

已有 HAL 的本机不需重复安装或重载 coreaudiod。自动应用安装到 `/Applications/NFA765 aptX Auto.app`，固定签名的启动器与用户态运行程序分开安装；运行程序位于 `/Library/Application Support/NFA765 aptX/runtime`，同样由 root 所有，普通用户不可改写，不依赖桌面路径。后端更新不会改变启动器签名，避免反复授权。升级前先停止自动服务。登录任务运行普通用户应用；开机 LaunchDaemon 仅执行 `/Library/Application Support/NFA765 aptX/bin/bridge_setup UID` 初始化易失共享内存，成功退出，不常驻编码、不保存密码。该二进制、目录及任务均由 root 所有，普通用户不可改写。

首次需在系统隐私设置授权 **NFA765 aptX Auto** 的辅助功能访问，以及系统实际弹出的蓝牙/自动化请求。后台身份与此前交互测试不同；未授权时等待，不绕过 TCC。自动版等待已配对耳机，约 45 秒间隔以公开 IOBluetooth API 有限尝试基础连接，离线超时不操作 UI；成功后才通过原生设置交接 A2DP。失败按 5/10/20/40/80/120 秒退避；传输子进程异常退出后，先通过公开 IOBluetooth API 释放该耳机的旧 ACL，再交接新连接，避免只剩 AVRCP。长时间离线继续等待。此路径仍依赖系统对蓝牙连接与隐私权限的实际响应。

会话启动器适配本机中文 Sequoia 蓝牙设置的辅助功能结构，点击前核验耳机名称及按钮尺寸。连接完成后尽量恢复原前台应用。两条独立 L2CAP 通道完成 aptX 配置及回读，原生输出出现后才选择为默认输出。已有用户级会话锁避免多开竞争。

`python3 scripts/auto-service.py status` 同时查看服务、会话及实时 CoreAudio 默认设备。`start` 启用本次和以后登录自动运行；`stop` 通过 launchctl 持久停用并等待旧任务移除，避免刚停止又重启的竞态。`python3 scripts/start-aptx.py` 仍可手动运行单次会话。正常停止会尝试恢复普通原生耳机输出；失败时在原生蓝牙设置连接耳机即可。

信令现在区分 Discover、GetCapabilities、GetConfiguration、DelayReport 与 Start/Suspend/Close/Abort，普通查询不再无条件终止会话。新增单元测试验证本地 SEID、报文长度、响应和重连动作，以及后台离线、权限、重试退避。自动服务实测加载、用户进程被杀后重启、停用/重启；开机初始化任务已加载执行并以 0 退出。本次已完成新后台应用的正规辅助功能授权，由真实 LaunchAgent 自动协商并选中 aptX，30 秒音乐播放完成。实测 SIGKILL 传输进程后自动重连；补齐旧 ACL 清理后从退出到新会话就绪约 **9.06 秒**，证据 `research/auto-recovery-updated-20261106.json`。恢复后 60 秒音乐播放完成，用户确认“音乐正常，没有杂音”。重启和睡眠唤醒尚未实测。

没有实时传输心跳时，HAL 不应保留可选 aptX 输出。用户进程独占锁防止多个发送者竞争同一队列；音频回调只进行有界的原子队列操作，不运行蓝牙 API 或编码器。

## 卸载与回滚

先运行 `python3 scripts/auto-service.py uninstall` 停用并移除用户启动项，再运行 `sudo bash scripts/uninstall-auto.sh`，自动应用及初始化程序会移至备份；基础 0.5 与 HAL 保留。

如还要卸载 HAL，退出使用 aptX 的播放器，运行 `sudo bash scripts/uninstall-hal.sh`，将 `/Library/Audio/Plug-Ins/HAL/NfaAptx.driver` 移到备份目录并重载 coreaudiod。原生蓝牙设置重新连接耳机即可回到系统原有音频。无需恢复 EFI 或 0.5 基础备份。

## 研究限制与证据

独立 CBClassicManager 客户端保留 ACL，在原生 UI 释放 A2DP 后接管信令；媒体通道需要第二个独立 manager session。使用当前系统可用的私有 CoreBluetooth 接口，未绕过 entitlement、修改 Apple 签名或注入系统进程。私有接口依赖具体系统版本。

当前 socket 为 SOCK_STREAM，串行 AVDTP 请求会校验事务标签与响应；对任意分片/合并、媒体包边界、其他耳机的完整协议互操作、异常恢复仍需要工程完善。尝试 CBL2CAPChannel 的逐包发送接口未在本机经典通道取得可用结果，默认仍使用 legacy 非阻塞流；不宣称已解决完整逐包传输。正式稳定版本需补齐这些问题，不能仅依据耳机接受配置宣称可用。

`research/aptx-tone-test-4.txt` 保存完整四秒 aptX 发送和正常 Suspend/Abort；`research/native-bridge-live-1.txt` 保存首次原生默认输出选择与播放器路径，及随后出现的调度保护退出。`research/native-bridge-*.txt` 保存后续持续/暂停/恢复测试，判断结果应查看完整退出状态。

编码后端 libfreeaptx 0.2.2，固定提交、来源和哈希见 `third_party/libfreeaptx/SOURCE.json`。许可证 LGPL-2.1-or-later，原始源码、COPYING 和可替换动态库随项目保留；未将 Windows 厂商驱动作为可直接加载的 macOS 驱动。

0.5 基础完整备份在桌面 `NFA765-Bluetooth-0.5-基础备份-20261106-073039` 目录及同名 ZIP，另有 `/Volumes/Data` 副本。备份含配对秘密，不公开分发。研究日志含本机设备标识，分享前应脱敏。
