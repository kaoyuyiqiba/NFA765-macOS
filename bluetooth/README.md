[English](README.en.md) | [仓库首页](../README.md)

> 本目录为统一发布包所含 **Nfa765Bluetooth 0.1.0** 固件加载器的对应源码，二进制与已发布脱敏 OC 中的副本一致。音频开发期间“基础 0.5”是历史备份的版本标签，不是此 kext 的 CFBundleVersion。以下为加载器原始记录；后续 IE 80S BT 的 aptX / LHDC 实机音频结果见 [音频模块](../addons/nfa765-audio/README.md)。

# NFA765 / WCN6855 macOS 蓝牙固件加载器 0.1.0

这是针对本机 `USB 0489:E0E1` 的首个可编译候选。它只完成 Qualcomm
WCN6855 固件初始化，然后释放 USB 蓝牙接口给 macOS 原生蓝牙栈；系统设置、
菜单栏、配对、键鼠和音频均使用 Apple 原生界面，不提供第三方蓝牙 UI。

当前状态：固件加载器 0.1.0 与现有 EFI 原生接管设置已加载；最终补充的
macOS 持久兼容偏好已修复无法开启与随机地址扫描初始化失败。
系统信息显示真实地址、On 与 USB；原生蓝牙设置开关开启；实际收到 BLE 广播。
服务重启后再次验证通过。原生配对、音频、键鼠、冷启动 DFU 下载和睡眠唤醒未验证。
本次 warm boot 固件状态为 0xE0，没有执行 DFU 下载。

## Sequoia 原生初始化兼容设置

本机 Darwin 24.6.0 原生栈在不支持的多广播初始化返回 STATUS 152 后，
跳过 LE Set Random Address，却选择随机地址扫描，导致 HCI 0x12 / STATUS 718。
使用原生偏好 `LE/SupportsMultipleAdvertising=false` 后，进入已有单广播路径，
随机地址由系统正常生成，2005 和 200C 都返回成功。无需修改 Apple 程序、
禁用随机地址隐私或增加界面程序。该设置关闭多广播支持，不保证 AirDrop、
Continuity 或其他依赖扩展能力的服务可用。

安装到同型号控制器和已验证系统时，在本目录运行：

```sh
sudo /usr/bin/python3 scripts/configure-native.py apply --backup /path/to/new-backup.plist
sudo /usr/bin/python3 scripts/configure-native.py status
```

脚本校验 USB 0489:E0E1 和 Darwin 24.6.0；备份路径必须尚不存在。
它写入 root 用户的 bluetoothd 偏好并保留其余键，设置在下一次原生栈初始化时读取。
这部分保存在 macOS 系统盘，复制 EFI 不能替代它。已运行正常时无需重新安装。

回退只恢复该键的原值，保留之后的其他设置：

```sh
sudo /usr/bin/python3 scripts/configure-native.py restore --backup /path/to/new-backup.plist
```

`OverrideUsePublicAddress=1` 已做临时测试：原生扫描仍选随机地址，故障未解决，
已恢复。最终方案保留原生随机地址机制。

## 实现依据

Linux 已将 `0489:E0E1` 明确列为 WCN6855。这里移植其 USB 初始化顺序：

1. 厂商 IN 请求 `0x09` 读取 20 字节 ROM/patch/RAM/board 版本；`0x05` 读状态。
2. 仅在 patch 未更新且 DFU ROM 匹配、版本更高时加载 rampatch，防止错刷和降级。
3. 通过厂商 OUT 请求 `0x01` 发送 rampatch 的 40 字节头、NVM 的 4 字节头；
   剩余内容按 4096 字节分块写到 bulk endpoint `0x02`。
4. 根据 ROM、board id 和 GF RAM 版本选择 NVM；WCN6855 2.1 下载后等待 100 ms。
5. 关闭 pipe/interface/device，把标准 USB HCI 接口交给 macOS。当前 EFI 中已有
   `Lilu.kext` 与 `BlueToolFixup.kext`，后者负责让新系统接受非 Apple 控制器。

LEHP NVM 不会自动启用，因为 Windows 静态包不能证明本机需要它。只有明确添加
启动参数 `-nfa765btlehp` 才选 LEHP 变体。常规调试日志参数为
`-nfa765btdebug`。

## 构建与检查

```sh
bash scripts/test.sh
bash scripts/build.sh DEBUG
bash scripts/build.sh RELEASE
```

产物为 `build/<variant>/Nfa765Bluetooth.kext`。构建只生成文件，不加载 kext、
不修改 EFI，也不重启。

## OpenCore 首次实测建议

先备份可启动 EFI，并确保有备用启动盘。把 `Nfa765Bluetooth.kext` 加入
`EFI/OC/Kexts` 和 `Kernel -> Add`，建议顺序为 `Lilu.kext`、
`BlueToolFixup.kext`、`Nfa765Bluetooth.kext`。本机现有
`BrcmPatchRAM3.kext`/`BrcmFirmwareStore.kext` 不匹配 `0489:E0E1`，但在确认
NFA765 稳定后可再清理原 DW1560 项，首次测试不要同时扩大变量。

本机 Sequoia / iMacPro1,1 的首次实测还要求追加 `-btlfxboardid`，并在 OpenCore
NVRAM/Add 设置 `bluetoothInternalControllerInfo` 为 14 个零字节、
`bluetoothExternalDongleFailed` 为 1 个零字节；NVRAM/Delete 含对应键才能替换旧值。
这两项已写入本机 EFI，第二次重启已确认生效，原生 USB HCI 已打开。

重启后运行：

```sh
bash scripts/verify-native.sh
```

成功标准：IORegistry 中 `Nfa765FirmwareLoaded=Yes`、stage 为
`native-handoff-ready`，原生 bluetoothd 成功打开 USB HCI，且
`system_profiler SPBluetoothDataType` 显示非 NULL 地址和 Power On。只看到加载器
不代表原生 HCI 已接管。

若失败，保留完整日志并从备用 EFI 回退；不要尝试 LEHP 或其他 board 文件，先按
`QcaRomVersion`、`QcaRamVersion`、`QcaBoardId` 和失败 stage 定位。

## 本机 HCI 诊断工具

`tools/hci_probe.c` 精确匹配本机 USB，使用 IOUSBLib 查询和显式发送 HCI 命令。
必须在原生服务已释放接口时才可打开，不能与原生服务并发占用接口；不要绕过
占用检查。默认只读，不下载固件、不修改配对记录。`commands` 模式仅供有界诊断，
执行扫描测试后必须关闭扫描并释放 USB。静态随机地址在 HCI Reset 后失效，
提前设置一次不是原生服务的持续修复。

`tools/decode_pklg.py` 可读取 macOS 原生 PacketLogger 文件，并按 `--opcode`
过滤，已用本机实际抓包检查。抓包可能包含设备标识，应仅保留在本地。

原生抓包调试域经本机二进制核实为 `com.apple.MobileBluetooth.debug`，
嵌套键 `HCITraces/HCIFileTraces`。`debugSettings` 是队列名，不能当作调试域。
恢复偏好需要删除临时新增键再恢复备份；`defaults import` 会保留额外键，
不能仅以 import 成功作为恢复证明。
