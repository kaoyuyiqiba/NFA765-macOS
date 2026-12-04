# 0.7.6 崩溃与启动关联修复依据

## panic

用户提供和系统留存的Kernel-2026-11-07-192603.panic相同。Wifi UUID 5E26E960-A907-3810-A72B-05F93D2F01C8。载入基址0xffffff80089e9000，RIP 0xffffff8008a436c8，偏移0x5a6c8，对应ieee80211_proto.c的ba_token=ic->ic_dialog_token++。反汇编为movzbl 0x2469(%rdi),%eax，RDI=0，故障地址CR2=0x2469。上层定时器来自node_addba_request，ni_ic为空。

初始BSS在node_lateattach通过raw allocator分配，没有setup_node。传统加入通过node_copy得到ni_ic；显式SAE只原地填充BSS。0.7.5恢复节点timer、开放HE TX聚合后首次触发此路径。修复lateattach、SAE reset的owner绑定，ADDBA入口参数校验和回调RUN/接口运行/端口/当前BSS检查。没有通过关闭HE聚合规避崩溃。

新增真实TX BA生产函数和timer回归，替换旧测试中的addba_request空stub，覆盖0.7.5漏测路径。用旧SAE reset作为反事实源，ni_ic检查与同一BSS后续TX检查均失败；修复源通过。输入frame、mbuf、节点、锁和timer都走现有生产实现，硬件/系统API边界由测试替代。

## AP暂拒

当前启动QwzLog：40.688秒AP关联状态30；后续51.183秒状态0，55.187秒reason15，未观察到M1。因此不能宣称所有认证失败已被解释。

Linux v6.6 net/mac80211/mlme.c 5372行起：状态WLAN_STATUS_ASSOC_REJECTED_TEMPORARILY、Timeout Interval type WLAN_TIMEOUT_ASSOC_COMEBACK时保留关联事务，在AP指定TU之后重试。原始文件、git blob与SHA256在panic076-reference。

本移植只针对当前6GHz/SAE/PMF关联，验证BSSID/接收地址，完整解析IE并拒绝重复/截断/错误类型，uint64换算TU并向上取整。不缩短AP等待时间，最多两次，每次最多20秒，仍受native30秒期限控制。成功关联取消timer；cleanup排空并释放timer；失效状态不发送。新日志将确认本AP是否返回该IE与等待值，未声称已通过实机。
