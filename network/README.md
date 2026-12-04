# Historical 0.7.6 Development Notes

For the current 0.8.0 source, build steps and validation limits, see
[the repository README](../README.md). The version-specific notes below are
historical and are not current installation instructions.

0.7.5 的 panic 已由匹配 UUID 的 dSYM 定位至 ieee80211_addba_request，故障指令读取 ic+0x2469，RDI=0，与 CR2=0x2469 完全吻合。6 GHz SAE 直接复用初始 BSS，绕过 setup_node/node_copy，ni_ic 未初始化；新启用的HE TX BA定时器访问空指针。本版在初始BSS建立和SAE新会话边界绑定接口，并阻止失效/未授权/断线节点的聚合请求回调。

下一启动日志显示AP先返回状态30（暂时拒绝关联），后续关联成功但未观察到EAPOL M1，最终reason15。参考Linux v6.6 mac80211 mlme.c，新增解析Timeout Interval IE并等待AP指定的Association Comeback后重发关联请求：保留当前SAE认证和PMKSA，不重新认证、不跳过PMF。仅6GHz/SAE/PMF/待关联状态允许；每个会话最多两次，单个等待最多20秒，保留原生30秒总期限。缺失/无效/超长IE仍正常失败。当前AP是否携带有效Comeback IE尚待实机新日志确认；该改动不能证明已解决所有开机连接失败。

保留0.7.5的会话防重放重置、HE-only聚合接收与重排清理。新增测试执行真实SAE重置→TX BA定时器→ADDBA请求/响应/异步接受，以及实际status30解析→定时器→关联请求。此版不含固件变更，仍打包原始amss/m3/board/regdb。80/160MHz保持原协商路径；吞吐和双向稳定性仍未通过。

Drivers为配套双驱动，Source含源码/固件，Symbols为匹配dSYM，Reports含panic定位、差异、回归与部署证据。SAE认证服务二进制与0.7.5相同；本机保留原签名开机兼容助手1.0与受限系统钥匙串凭据；Optional附带仅增强日志的1.1源码，因更换签名会要求重新批准钥匙串访问，本轮未启用1.1。

部署后必须用户手动重启。先等待约一分钟，不主动连接，检查实际加载0.7.6和开机日志。当前内核运行的仍是发生过panic的0.7.5，不能用它继续连接压力测试。此包的离线测试、编译及OC校验不代表新驱动已实机稳定。

保持私有Wi-Fi地址关闭。不热卸载或叠加加载，不自动重启或关机。回退请优先使用Data中保留的0.7.4完整EFI；新增的0.7.5备份仅用于保留故障现场，勿把它称为稳定版。
