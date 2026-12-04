# 0.6.8 SAE 认证与无线接入

本版把 hostap 2.11 的 SAE/H2E 核心、用户态 worker 和内核 broker 接到实际 qwx 管理帧。离线测试和编译已完成；真实连接须在新驱动启动后验证。

认证顺序：原生 join 的明确 SAE 密码 → root 服务已 claim → 暂存密码（最多 10 秒）→ 取消扫描并拆除旧 peer → seed 真实 6 GHz 候选 → HE20 vdev 和 peer → radio ready → generation 绑定的 SAE Commit/Confirm → WMI 真实发送完成 → 安装 SAE PMKSA/PMKID → ASSOC → WPA3 EAPOL → DHCP。不会发送 Open System Authentication，也不会退回 WPA2。

真实频率、双方 MAC、SSID、generation 与 TX ticket 共同隔离会话；WMI desc_id 使用独立 opaque cookie，避免取消后的迟到完成误完成新 descriptor。发送入队不算发送成功。断开、关无线、换 MAC、休眠、停止、owner 退出和超时会擦除认证数据；锁内只操作 broker，释放 auth lock 后才调用 radio，避免与 spl 逆序。

6 GHz 有独立频道与 BSS 缓存，候选最多有效 15 秒，监管 epoch 变化立即撤销。发射权限来自匹配 AP 类型的实际 client rules，接收用 AP 扫描规则不能授权发射。功率取固件 EIRP、PSD 与 AP 默认普通客户端 TPE 的最严限制。固定 HE20，不从 AP 的 320 MHz operation 推导伪造的 5 GHz center。

首版支持 group 19/H2E、CCMP-128、BIP-CMAC-128、PMF、LPI regular client；暂不支持 OWE、FT、SP/AFC、GCMP、密码 ID 或 6 GHz 宽带宽。服务核心密码容量 128 字节，但当前 Apple 原生 ABI 的明确密码槽为 32 字节，仍保持这一界限。

用户态静态链接 OpenSSL 3.5.9，内核不链接 OpenSSL。Darwin 的 mlockall 返回 ENOSYS，因此显式 mlock IPC 与 worker 持久结构；hostap/OpenSSL 的临时堆可能换页，不能声称全部密钥内存锁定。禁用 core dump，密码只通过 root 专用内联 IOKit 通道传递，释放时擦除。

构建与测试见 ../distribution/编译与验证.md。工具：nfa-authd --check-memory 只验证内存锁定；--probe 只读查询；--serve 取得独占 owner 并处理真实请求。需要 root，不接受密码命令行参数。launchd 配置在 distribution/org.nfa765.sae-auth.plist。

重启后应核对服务 ready、内核 SAE phase/RX/TX completion、association submission errno，再依次验证 ASSOC/EAPOL、DHCP、ping 和数据传输。原生请求若只给 PMK 而没有明确 SAE 密码，仍会被拒绝，应保存非密钥 Join 元数据继续核对 ABI。
