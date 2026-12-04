# 0.7.5 对照依据与验证边界

## 重连

0.7.4 的实机日志在 uptime 2558.337、2559.338、2560.339、2561.339 收到 EAPOL SAE M1，随后由 ieee80211_recv_4way_msg1 的 ni_replaycnt_ok && received <= ni_replaycnt 分支拒绝（原第221行），AP约4秒后 reason15 去认证。此前报告说“没有观察到M1”仅覆盖后续尝试；这轮日志提供了更具体的计数器证据。

普通 Open System 认证的 ieee80211_auth_open 清除 ni_replaycnt_ok 并删除旧pairwise key。显式SAE绕过此函数，并且 node_cleanup 只释放IE、定时器和BA状态，不清除握手计数器与密钥；复用BSS节点时残留旧会话状态。

参考本包 auth/vendor/wpa_supplicant-2.11/src/rsn_supp/wpa.c 的 wpa_sm_notify_assoc（约4246行）：清除 rx_replay_counter、rx_replay_counter_set、renew_snonce并清理旧PTK。这是Linux配套认证状态机的做法；驱动侧 peer/REO拆除参照已有Linux v6.6 ath11k mac.c/agg-rx.c。

新增 qwx_6_reset_session 只允许 STA/SCAN 且旧peer已拆除的边界，删除旧key、清除PTK/PMK副本和replay有效位、接收序列号、旧associd并重新设置节点timer；PMKSA缓存独立保留，verified SAE broker继续绑定新PMKID。RUN/rekey时拒绝清理，同一连接内EAPOL重放检查保留。

回归先设置前会话counter=42，证明新M1 counter=7被旧分支拒绝；调用生产session reset后，真实PMKSA/M1/M2路径恢复发送M2，再验证当前连接counter=8时重放7仍拒绝。未在离线环境宣称真实硬件M3/M4完成。

## HE-only聚合

Linux v6.6 net/mac80211/agg-rx.c（ieee80211_start_rx_ba_session，约280行）明确允许 ht_supported 或 he_cap.has_he。原始文件与Git blob/SHA256位于reconnect-reference/source.json。

旧net80211接收ADDBA、BAR、A-MSDU以及TX聚合资格仅检查NODE_HT。合法6GHz关联没有HT IE/HT标志，只有NODE_HE，因而不能走相应host聚合路径。0.7.5扩展这些检查到HT或HE，保留RSN/端口授权/管理帧保护，不伪造HT能力，保守沿用64帧BA窗口。固件设置仍通过已有异步qwx RX REO路径完成。

NODE cleanup在全部timer取消/排空后释放BA重排序缓冲；旧peer拆除时清除已取消BA任务的位图。新增BA请求/接受/拒绝诊断，不输出密钥和密码。

新测试执行生产ADDBA接收函数→异步driver返回EBUSY→正式accept→BAR→DELBA，并覆盖HT原路径、HE-only、不支持聚合、未授权、非RUN、no-ACK、短帧、driver错误、窗口收敛及不支持的delayed BA。旧版input/output作为反事实源时2599项检查中16项失败，修复后最终2602项均通过（新增3项为握手后的重放保护验证）。节点生命周期测试包含HE-only活动BA buffer和首尾mbuf释放。

## 实机基线与限制

当前运行0.7.4，没有热替换。NAS短下载39.50Mbps；路由器短下载39.93Mbps，2MiB窗口39.83Mbps，4流40.73Mbps。AP活动时PHY下行1297.1Mbps/HE160/2NSS，不等于吞吐。既有flow计数没有发现RX丢包、cookie/route错误或补环短缺；native TCP头检查无损坏、无sequence gaps。路由器BA快照有部分TID session，不能仅凭源码门槛断言它解释了所有吞吐损失；仍需0.7.5实机对照。

单流/多流和窗口试验均不能排除其他固件/无线/调度问题。没有通过降低安全性、更改AP频宽或全局TCP参数掩盖问题。0.7.5需冷启动、BA日志、吞吐、断开/重连与双向满载后方能判断效果。
