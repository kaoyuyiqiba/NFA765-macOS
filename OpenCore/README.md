# 本机 OpenCore 1.0.8 脱敏参考配置

从当前硬盘ESP复制 `EFI/Boot` 与 `EFI/OC`，不修改机器实际启动EFI。系统 macOS 15.8.1（24H32）、x86_64，模拟机型 iMacPro1,1。
CPU Intel Q1LR、MI50 16GB、16GB DDR4、NFA765、PM961约1TB、Realtek千兆；主板型号尚未确认，详见仓库首页。

## 脱敏范围

- 清空 SystemSerialNumber、SystemUUID、MLB，ROM置零；清除ApECID及OC密码哈希、盐。
- 去除NVRAM中机器蓝牙身份与启动卷定位项，不包含个人运行日志或NVRAM转储。
- 排除历史config备份、标记文件和Microsoft BCD/Recovery、rEFInd、FydeOS启动文件。
- config中的FydeOS菜单项仍保留，使用者未安装该系统时应自行禁用。
- kext启用/禁用状态保留；旧DW1560 Wi-Fi注入项及旧IOSkywalk阻止项已禁用，不能为NFA765随意重新启用。
- USBToolBox/UTBMap、ACPI、CPUID、MI50 PCI路径及音频layout均为本机配置，不是通用设置。

其他机器必须自行生成SMBIOS身份，调整映射与设备路径，再用ocvalidate校验。不要使用全零身份登录Apple服务，不要覆盖唯一启动EFI；先保留完整备份和可用启动U盘。
本包为参考配置，不是完整磁盘恢复包。macOS默认启动项还取决于机器NVRAM，脱敏包不保证在其他机器上保持相同默认系统。

## 当前关键项

OpenCore 1.0.8、OpenCanopy菜单，等待30秒；Nfa765Wifi/Nfa765Airport 0.8.0优化DEBUG；另有Nfa765Bluetooth 0.1.0，不能把Wi-Fi测试结论套用于蓝牙。
其他组件与版本见 `组件清单.json`。第三方组件保留原始许可与元数据。
启动参数保留 `-wegnoigpu alcid=12 brcmfx-driver=2 -btlfxboardid`；其中有历史继承项，本次仅整理发布，不无依据清理实际配置。
配置里已有的禁用旧组件仅保留现场状态，不代表需要启用。

固定地址、恢复出厂地址与轮换模式首次连接已有单次实测；到期换址、睡眠唤醒、长期稳定性未验证，持续双向满载尚有问题。
