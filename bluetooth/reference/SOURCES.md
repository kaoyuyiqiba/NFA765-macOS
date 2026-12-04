# 固定参考来源

- Linux `drivers/bluetooth/btusb.c`，本地引用提交
  `05441d697f7f9a927264f4058cbbc6a03dfcac9d`。使用 WCN6855 设备表、
  `qca_version` ABI、DFU 请求号、40/4 字节头、EP2 bulk、board/GF 选择与
  WCN6855 2.1 的 100 ms reset wait。在线交叉检查版本为 codebrowser 的 Linux
  v6.19-r。
- Acidanthera BrcmPatchRAM，提交
  `65389020769837e92e9fb939bac34bd9a3e25bb2`。仅参考 macOS
  `IOUSBHostDevice`/`IOUSBHostInterface` 生命周期和释放接口后交给系统 transport
  的做法；许可副本见 `LICENSE.BrcmPatchRAM-GPL-2.0`。
- Windows 驱动包来自用户提供的 `/Volumes/Data/nfa765_win.zip`。只嵌入其中的
  21 个 `.dfu`；`btfilter.inf` 仅用于核对 `0489:E0E1`、系统 `BthUsb` 传输和
  `VsMsftOpCode=0xFD70`。逐文件哈希见 `firmware/SHA256SUMS`。

Windows `.sys` 没有被链接、转换或打包进 kext。
