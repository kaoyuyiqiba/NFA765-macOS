# 0.5.2 PHY 实现与参考

新增代码在 adapter/phy.c、compat/include/qwzmac/phy.h；其调用位于 qwx、net80211 及原生状态接口。该版本是编译及用户态回归通过后交付的实验候选；尚无实机 HE160、2402 Mbps 或吞吐量结果。

公开参考固定为 Linux v6.6：ath11k/mac.c 的 VHT/HE peer 参数、NSS ratio、HE PPE 和能力生成；ath11k/dp_rx.c、dp.h 的 HTT USER_RATE 格式、NSS、BW、GI；include/linux/ieee80211.h 的 HE 字段定义。原始文件和 SHA256/URL 记录在本目录 phy-reference/。遵循原始文件各自许可证；新增实现沿用本项目 GPL-2.0-only。原有 OpenBSD 版权头保留。

Windows 对照资料来自用户提供的 nfa765_win.zip。INF 2.0.0.1339 指向 NFA765/WCN685x 2.1 板级配置，默认自动带宽及 11ax 开启；抓取未包含当次实时 LinkSpeed。用户确认同热点约 2.4 Gbps，作为目标条件参考，不作为本版验证证据。本包不包含 Windows 可执行代码；板级固件继续使用已有 Linux firmware 版本。

## 行为

- 固件 services、RF chainmask、双方 MCS map 和信道监管许可共同决定可用模式；不强制国家码或 160 MHz。
- 支持连续 5 GHz 80/160，保留传统及 revised-160 VHT operation；HE operation 中的可选 VHT 信息也先校验长度再处理。
- 160 MHz 不满足时检查主 80 MHz，再回退 40/20；检查每个子信道的许可。未知 NSS ratio 禁用 160 MHz。
- HE PPE 最多 25 字节，包含跨字节解析和截断拒绝。本地不直接复制固件 PPE 内部结构，使用保守 16us padding。
- VDEV 启动、peer 和状态使用同一信道计划。ASSOC 后只用协商 flags；运行中广播更宽带宽不重置。缩窄必须在非扫描状态三次确认并跨越 500 ms，之后通过现有任务恢复，不在 RX 回调等待固件。
- 速率由最后一个可接受的 HTT USER_RATE 样本计算，区分协商信道宽与该包 TX 宽，保留实际 NSS/GI。2401960784 bit/s 显示约 2402 Mbps；没有样本返回未知。前端刷新状态时同步 IOLinkSpeed。

## 明确边界

没有启用 TXBF、TWT 或动态分片控制。6 GHz、80+80 未实现。HE 非 SU 样本只在 RU tone 分配有效且不超出带宽时计算，否则保留最后有效样本；此固件的实际上报仍需抓取验证，不能承诺所有流量都有速率。PHY 数学和合成事件测试不等于固件实机验证，链路速率不等于文件下载速度。

测试直接调用生产 capability/channel/peer/PPDU/PPE/扫描 IE 代码，覆盖 160/80/HT 回退、单流和 NSS ratio、监管子信道缺失、损坏 TLV、非连续 mbuf、跨字节 PPE、HE 可选 operation、活动 BSS operation 同步和输出缓冲区边界；原生接口另运行 6 组 ASan/UBSan 回归。测试结果和 ABI 报告见包内 Reports。

## 0.5.1 参考补充

新增固定 Linux v6.6 ath11k/reg.c、net/wireless/reg.c、ath11k/dp_tx.c 原始参考及 source.json SHA256/URL，分别用于 AUTO_BW 相邻规则处理及核对 PPDU 订阅；速率 RU tone 解释沿用已有 dp_rx.c。规则合并额外保留固件 band 最大带宽，不覆盖禁止项，不改变国家码或主动扫描策略。

新增只读 PHY 诊断不发送固件命令、不更改数据接口所有权、不包含 SSID/密码/MAC，也不打开 Debug。0.5.0 实机只确认 11ax/80 MHz，速率样本仍未知，用户报告断线但无法确定时间；此版本的修改效果需重启后验证。

## 0.5.2 关联一致性

VDEV 为接收 AP 帧可依据扫描信息选择宽度；AUTH 阶段生成的初始 firmware peer 参数必须只依照已协商 HT/VHT/HE 标志，与能力/MCS 表保持一致。net80211 在关联响应后才设置这些标志，初始 peer 保持 legacy，随后在 RUN 准备阶段配置协商后的 peer。对应 qwx_phy_peer_channel 与实际 qwx_peer_assoc_prepare/HT/VHT/HE/WMI flags 生产函数回归，旧版本有一个明确失败用例。

如果新宽度的 peer 关联失败，记录失败状态和 errno，并对同一 BSSID 使用主 80 MHz 重试；不更改 AP 广播/监管信息，重启清除。新增计数不打开日志、不发送诊断固件命令。
