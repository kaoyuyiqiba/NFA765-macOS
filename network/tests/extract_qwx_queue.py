"""Extract production queue/key/error paths; replace only hardware/time boundaries."""
import pathlib, sys
source=pathlib.Path(sys.argv[1]).read_text()
print('''#define getnsecuptime nfa_test_uptime
#define tsleep_nsec nfa_test_key_sleep
#define wakeup nfa_test_key_wakeup
#define task_add nfa_test_recovery_add
#define ieee80211_set_link_state nfa_test_key_linkstate
#define ieee80211_release_node nfa_test_release_node
''')
print(source[:source.index('\n#include <dev/ic/qwxvar.h>')]+'\n#include <dev/ic/qwxvar.h>')
print('''
int qwx_wmi_mgmt_send(struct qwx_softc *,struct qwx_vif *,uint8_t,uint32_t,struct mbuf *,struct qwx_tx_data *);
int qwx_wmi_vdev_install_key(struct qwx_softc *, struct wmi_vdev_install_key_arg *, uint8_t);
uint16_t qwx_dp_rx_h_msdu_start_msdu_len(struct qwx_softc *, struct hal_rx_desc *);
void qwx_dp_rx_null_q_desc_sg_drop(struct qwx_softc *, int, struct qwx_rx_msdu_list *);
struct rx_attention *qwx_dp_rx_get_attention(struct qwx_softc *, struct hal_rx_desc *);
int qwx_dp_rx_h_attn_msdu_done(struct rx_attention *);
int qwx_dp_rx_h_msdu_end_first_msdu(struct qwx_softc *, struct hal_rx_desc *);
int qwx_dp_rx_h_msdu_end_last_msdu(struct qwx_softc *, struct hal_rx_desc *);
uint8_t qwx_dp_rx_h_msdu_end_l3pad(struct qwx_softc *, struct hal_rx_desc *);
void qwx_dp_rx_h_ppdu(struct qwx_softc *, struct hal_rx_desc *, struct ieee80211_rxinfo *);
int qwx_dp_rx_h_mpdu(struct qwx_softc *, struct qwx_rx_msdu *, struct hal_rx_desc *);
uint8_t qwx_dp_rx_h_mpdu_start_tid(struct qwx_softc *, struct hal_rx_desc *);
int qwx_dp_rx_h_rxdma_err(struct qwx_softc *, struct qwx_rx_msdu *);
void qwx_dp_rx_deliver_msdu(struct qwx_softc *, struct qwx_rx_msdu *);
''')
for name in ('qwx_auth_mgmt_done','qwx_tx_find_free_id','qwx_mac_mgmt_tx_tagged','qwx_auth_mgmt_tx','qwx_wmi_process_mgmt_tx_comp','qwx_key_command_failed','qwx_key_command',
             'qwx_key_complete','qwx_clear_hwkeys','qwx_vif_purge',
             'qwx_dp_tx_ring_free_tx_data','qwx_dp_rx_h_null_q_desc',
             'qwx_dp_rx_h_reo_err','qwx_dp_rx_wbm_err'):
 start=source.index('\n'+name+'(')
 start=source.rfind('\n',0,start)+1
 previous=source[:start].splitlines()[-1:]
 if previous and previous[0].startswith('static '):
  start=source.rfind('\n',0,start-1)+1
 end=source.index('\n}\n',start)+3
 print(source[start:end])
