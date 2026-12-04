/* Real production functions; only firmware, time and node-release boundaries
 * are substituted. GPL-2.0-only. */
#include "../build/test/qwx_queue_impl.c"
static struct qwx_softc queue_sc;
static struct ieee80211_node queue_node;
static struct bus_dma_tag queue_tag={0,0xffffffffUL};
static uint64_t clock_ns;
static unsigned waits,sends,recoveries,wakes,releases,delivered;
static int send_error,reply_status,mode,mpdu_error;
static struct wmi_vdev_install_key_arg sent_arg;
enum { REPLY_OK, NO_REPLY, SPURIOUS, WRONG_ID, WRONG_MAC, WRONG_VDEV, TIMEOUT_RACE, SYNC_REPLY };
#define CHECK(c) do { ++*checks; if (!(c)) { ++*failures; \
 qwzmac_log("FAIL queue/key %d: %s\n",__LINE__,#c); } } while (0)
uint64_t nfa_test_uptime(void) { return clock_ns; }
void nfa_test_key_wakeup(const volatile void *p) { (void)p; ++wakes; }
int nfa_test_recovery_add(struct taskq *q,struct task *t) { (void)q;(void)t;++recoveries;return 1; }
void nfa_test_key_linkstate(struct ieee80211com *ic,int state) { ic->ic_if.if_link_state=state; }
void nfa_test_release_node(struct ieee80211com *ic,struct ieee80211_node *ni)
{ (void)ic;(void)ni;++releases; }
static uint32_t mgmt_wire_cookie;
static unsigned mgmt_callbacks,mgmt_success;
static uint64_t mgmt_generation;
static uint32_t mgmt_ticket;
static int mgmt_send_error;
int qwx_wmi_mgmt_send(struct qwx_softc *sc,struct qwx_vif *v,uint8_t p,
 uint32_t cookie,struct mbuf *m,struct qwx_tx_data *d)
{
 (void)sc;(void)v;(void)p;mgmt_wire_cookie=cookie;
 if(mgmt_send_error)return mgmt_send_error;
 d->m=m;return 0;
}
static void mgmt_done(struct ifnet *ifp,uint64_t gen,uint32_t ticket,int ok)
{
 (void)ifp;++mgmt_callbacks;mgmt_generation=gen;mgmt_ticket=ticket;mgmt_success=ok;
}
static struct mbuf *mgmt_frame(void)
{
 uint8_t bytes[128]={0xb0};return m_devget((char *)bytes,sizeof(bytes),0);
}
static void mgmt_transport_test(int *checks,int *failures)
{
 memset(&queue_sc,0,sizeof(queue_sc));memset(&queue_node,0,sizeof(queue_node));
 struct qwx_vif *v=&queue_sc.sc_vif;struct ifnet *ifp=&queue_sc.sc_ic.ic_if;
 queue_sc.sc_dmat=&queue_tag;ifp->if_qwzmac_auth_tx_status=mgmt_done;
 mgmt_callbacks=0;mgmt_send_error=0;
 for(unsigned i=0;i<8;i++)CHECK(!bus_dmamap_create(&queue_tag,2048,1,2048,0,
    BUS_DMA_WAITOK|BUS_DMA_ALLOCNOW,&v->txmgmt.data[i].map));
 CHECK(!qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),11,1));
 uint32_t first=mgmt_wire_cookie;CHECK(first>=8 && first<512);
 CHECK(v->txmgmt.queued==1 && !mgmt_callbacks && v->txmgmt.data[0].auth_generation==11);
 struct wmi_mgmt_tx_compl_event c={.desc_id=first+8,.status=0};
 qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(!mgmt_callbacks && v->txmgmt.data[0].m);
 c.desc_id=first;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(mgmt_callbacks==1 && mgmt_success && mgmt_generation==11 && mgmt_ticket==1);
 CHECK(!v->txmgmt.data[0].m && !v->txmgmt.data[0].ni &&
       !v->txmgmt.data[0].auth_generation && !v->txmgmt.data[0].map->dm_mapsize && !v->txmgmt.queued);
 qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);CHECK(mgmt_callbacks==1);
 v->txmgmt.cur=0;
 CHECK(!qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),12,1));
 uint32_t second=mgmt_wire_cookie;CHECK(second!=first);
 qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);CHECK(mgmt_callbacks==1 && v->txmgmt.data[0].m);
 c.desc_id=second;c.status=1;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(mgmt_callbacks==2 && !mgmt_success && mgmt_generation==12 && ifp->if_oerrors==1);
 mgmt_send_error=ENOBUFS;v->txmgmt.cur=0;
 CHECK(qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),13,1)==ENOBUFS);
 CHECK(!v->txmgmt.data[0].m && !v->txmgmt.data[0].auth_generation && !v->txmgmt.data[0].map->dm_mapsize);
 CHECK(mgmt_callbacks==2);mgmt_send_error=0;
 CHECK(!qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),13,2));
 uint32_t purged=mgmt_wire_cookie,serial=queue_sc.auth_tx_serial;
 qwx_vif_purge(&queue_sc);
 CHECK(mgmt_callbacks==3 && !mgmt_success && mgmt_generation==13 && mgmt_ticket==2);
 CHECK(!v->txmgmt.queued && queue_sc.auth_tx_serial==serial);
 CHECK(!qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),14,1));
 c.desc_id=purged;c.status=0;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(mgmt_callbacks==3 && v->txmgmt.data[0].m);
 c.desc_id=mgmt_wire_cookie;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(mgmt_callbacks==4 && mgmt_success && mgmt_generation==14);
 // A late SAE event must not finish an ordinary Open/WPA2 management slot.
 v->txmgmt.cur=0;
 CHECK(!qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),0,0));
 CHECK(mgmt_wire_cookie==0);qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(v->txmgmt.data[0].m && mgmt_callbacks==4);
 c.desc_id=0;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(!v->txmgmt.data[0].m && mgmt_callbacks==4);
 // Exercise wrap with the real bounded WMI IDs; successful completions reclaim IDs.
 for(unsigned n=0;n<140;n++) {
  v->txmgmt.cur=0;
  CHECK(!qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),15+n,1));
  CHECK(mgmt_wire_cookie>=8 && mgmt_wire_cookie<512);
  c.desc_id=mgmt_wire_cookie;c.status=0;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 }
 CHECK(mgmt_callbacks==144);
 // A purge quarantines all 63 IDs for a slot until late completions arrive.
 for(unsigned n=1;n<64;n++)queue_sc.auth_tx_ids[n*8]=2;
 v->txmgmt.cur=0;
 CHECK(qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),200,1)==ENOSPC);
 CHECK(!v->txmgmt.data[0].m && !v->txmgmt.data[0].map->dm_mapsize && mgmt_callbacks==144);
 c.desc_id=8;c.status=0;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(queue_sc.auth_tx_ids[8]==0 && mgmt_callbacks==144);
 CHECK(!qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),201,1));
 CHECK(mgmt_wire_cookie==8);
 c.desc_id=512;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(v->txmgmt.data[0].m && mgmt_callbacks==144);
 c.desc_id=8;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
 CHECK(mgmt_callbacks==145 && mgmt_generation==201 && !v->txmgmt.data[0].m);
 // All hardware slots may be in flight; reverse completions must resolve each cookie.
 memset(queue_sc.auth_tx_ids,0,sizeof(queue_sc.auth_tx_ids));
 uint32_t cookies[8];
 for(unsigned n=0;n<8;n++) {
  v->txmgmt.cur=n;
  CHECK(!qwx_mac_mgmt_tx_tagged(&queue_sc,v,0,&queue_node,mgmt_frame(),300+n,n+1));
  cookies[n]=mgmt_wire_cookie;
  CHECK((cookies[n]&7)==n && cookies[n]>=8 && cookies[n]<512);
 }
 CHECK(v->txmgmt.queued==8);
 for(unsigned n=8;n>0;n--) {
  c.desc_id=cookies[n-1];c.status=0;qwx_wmi_process_mgmt_tx_comp(&queue_sc,&c);
  CHECK(mgmt_generation==300+n-1 && mgmt_ticket==n);
 }
 CHECK(mgmt_callbacks==153 && !v->txmgmt.queued);
 for(unsigned i=0;i<8;i++)bus_dmamap_destroy(&queue_tag,v->txmgmt.data[i].map);
 memset(&queue_sc,0,sizeof(queue_sc));
}
static int complete_sent(void)
{
 struct wmi_vdev_install_key_complete_arg arg={.vdev_id=sent_arg.vdev_id,
  .key_idx=sent_arg.key_idx,.macaddr=sent_arg.macaddr,.status=reply_status};
 uint8_t wrong_mac[IEEE80211_ADDR_LEN]={9};
 if (mode==WRONG_ID) ++arg.key_idx;
 if (mode==WRONG_MAC) arg.macaddr=wrong_mac;
 if (mode==WRONG_VDEV) ++arg.vdev_id;
 return qwx_key_complete(&queue_sc,&arg);
}
int qwx_wmi_vdev_install_key(struct qwx_softc *sc,struct wmi_vdev_install_key_arg *arg,uint8_t pdev)
{
 (void)sc;(void)pdev;sent_arg=*arg;++sends;
 if (mode==SYNC_REPLY && !send_error) complete_sent();
 return send_error;
}
int nfa_test_key_sleep(const volatile void *p,int pri,const char *why,uint64_t ns)
{
 (void)p;(void)pri;(void)why;++waits;
 if (mode==SPURIOUS) {clock_ns+=MSEC_TO_NSEC(250);return 0;}
 if (mode==NO_REPLY || mode==WRONG_ID || mode==WRONG_MAC || mode==WRONG_VDEV) {
  if(mode!=NO_REPLY)complete_sent();
  clock_ns+=ns;return EWOULDBLOCK;
 }
 clock_ns+=MSEC_TO_NSEC(1);complete_sent();
 return mode==TIMEOUT_RACE ? EWOULDBLOCK : 0;
}
uint16_t qwx_dp_rx_h_msdu_start_msdu_len(struct qwx_softc *sc,struct hal_rx_desc *d)
{(void)sc;(void)d;return 64;}
void qwx_dp_rx_null_q_desc_sg_drop(struct qwx_softc *sc,int n,struct qwx_rx_msdu_list *l)
{(void)sc;(void)n;(void)l;}
struct rx_attention *qwx_dp_rx_get_attention(struct qwx_softc *sc,struct hal_rx_desc *d)
{(void)sc;return (void *)d;}
int qwx_dp_rx_h_attn_msdu_done(struct rx_attention *d) {(void)d;return 1;}
int qwx_dp_rx_h_msdu_end_first_msdu(struct qwx_softc *sc,struct hal_rx_desc *d)
{(void)sc;(void)d;return 1;}
int qwx_dp_rx_h_msdu_end_last_msdu(struct qwx_softc *sc,struct hal_rx_desc *d)
{(void)sc;(void)d;return 1;}
uint8_t qwx_dp_rx_h_msdu_end_l3pad(struct qwx_softc *sc,struct hal_rx_desc *d)
{(void)sc;(void)d;return 0;}
void qwx_dp_rx_h_ppdu(struct qwx_softc *sc,struct hal_rx_desc *d,struct ieee80211_rxinfo *r)
{(void)sc;(void)d;(void)r;}
int qwx_dp_rx_h_mpdu(struct qwx_softc *sc,struct qwx_rx_msdu *m,struct hal_rx_desc *d)
{(void)sc;(void)m;(void)d;return mpdu_error;}
uint8_t qwx_dp_rx_h_mpdu_start_tid(struct qwx_softc *sc,struct hal_rx_desc *d)
{(void)sc;(void)d;return 0;}
int qwx_dp_rx_h_rxdma_err(struct qwx_softc *sc,struct qwx_rx_msdu *m)
{(void)sc;(void)m;return 1;}
void qwx_dp_rx_deliver_msdu(struct qwx_softc *sc,struct qwx_rx_msdu *m)
{(void)sc;++delivered;m_freem(m->m);}
static void reset_key(void)
{
 memset(&queue_sc,0,sizeof(queue_sc));memset(&queue_node,0,sizeof(queue_node));
 queue_sc.sc_ic.ic_bss=&queue_node;queue_node.ni_port_valid=1;
 queue_sc.sc_ic.ic_if.if_flags=IFF_UP|IFF_RUNNING;
 queue_sc.sc_ic.ic_if.if_link_state=LINK_STATE_UP;
 sends=waits=recoveries=wakes=0;clock_ns=0;send_error=reply_status=0;mode=REPLY_OK;
}
void test_qwx_queue(int *checks,int *failures)
{
 mgmt_transport_test(checks,failures);
 struct qwx_tx_data data[8]={0};struct mbuf occupied={0};
 for(unsigned i=0;i<nitems(data);i++)data[i].map=(void *)1;
 CHECK(qwx_tx_find_free_id(data,8,0)==0);
 data[0].m=&occupied;
 for(unsigned i=0;i<32;i++)CHECK(qwx_tx_find_free_id(data,8,0)==1);
 CHECK(qwx_tx_find_free_id(data,8,7)==7);
 data[7].m=&occupied;CHECK(qwx_tx_find_free_id(data,8,7)==1);
 for(unsigned i=1;i<7;i++)data[i].m=&occupied;
 CHECK(qwx_tx_find_free_id(data,8,0)==-1);
 data[6].m=NULL;CHECK(qwx_tx_find_free_id(data,8,7)==6);
 data[6].ni=&queue_node;CHECK(qwx_tx_find_free_id(data,8,0)==-1);
 data[6].ni=NULL;data[6].map=NULL;CHECK(qwx_tx_find_free_id(data,8,0)==-1);
 CHECK(qwx_tx_find_free_id(NULL,8,0)==-1 && qwx_tx_find_free_id(data,0,0)==-1);
 CHECK(qwx_tx_find_free_id(data,8,8)==-1);
 reset_key();
 uint8_t mac[6]={0,1,2,3,4,5};
 struct wmi_vdev_install_key_arg arg={.vdev_id=2,.key_idx=1,.macaddr=mac};
 CHECK(qwx_key_command(&queue_sc,&arg,0)==0);
 CHECK(waits==1 && sends==1 && wakes==1 && !queue_sc.install_key_pending && !recoveries);
 CHECK(!complete_sent() && wakes==1); /* duplicate/unsolicited completion */
 reset_key();mode=SYNC_REPLY;
 CHECK(!qwx_key_command(&queue_sc,&arg,0) && !waits && wakes==1);
 reset_key();reply_status=1;
 CHECK(qwx_key_command(&queue_sc,&arg,0)==EIO && queue_sc.install_key_desynced && recoveries==1);
 reset_key();send_error=ENOBUFS;
 CHECK(qwx_key_command(&queue_sc,&arg,0)==ENOBUFS && !waits && recoveries==1);
 for(int m=NO_REPLY;m<=WRONG_VDEV;m++) {
  reset_key();mode=m;
  CHECK(qwx_key_command(&queue_sc,&arg,0)==ETIMEDOUT);
  CHECK(queue_sc.install_key_desynced && !queue_sc.install_key_pending && recoveries==1);
  CHECK(!queue_node.ni_port_valid && queue_sc.sc_ic.ic_if.if_link_state==LINK_STATE_DOWN);
  CHECK(clock_ns==SEC_TO_NSEC(1));
  mode=REPLY_OK;CHECK(!complete_sent()); /* late reply must not unquarantine */
  CHECK(qwx_key_command(&queue_sc,&arg,0)==EIO && sends==1 && recoveries==1);
 }
 reset_key();mode=SPURIOUS;
 CHECK(qwx_key_command(&queue_sc,&arg,0)==ETIMEDOUT && waits==4 && clock_ns==SEC_TO_NSEC(1));
 reset_key();mode=TIMEOUT_RACE;
 CHECK(qwx_key_command(&queue_sc,&arg,0)==0 && !queue_sc.install_key_desynced);
 reset_key();queue_sc.install_key_pending=1;
 CHECK(qwx_key_command(&queue_sc,&arg,0)==EBUSY && !sends);
 reset_key();mode=NO_REPLY;queue_sc.sc_ic.ic_if.if_flags=0;
 CHECK(qwx_key_command(&queue_sc,&arg,0)==ETIMEDOUT && !recoveries);
 reset_key();mode=NO_REPLY;
 struct ath11k_peer peer={0};
 CHECK(qwx_clear_hwkeys(&queue_sc,&peer)==ETIMEDOUT && sends==1 && waits==1);
 reset_key();CHECK(!qwx_clear_hwkeys(&queue_sc,&peer) && sends==WMI_MAX_KEY_INDEX+1);
 /* Exercise the actual error caller with real compat mbufs. ASan catches
  * repeated frees; each failed MPDU must increment ierrors once, not deliver. */
 reset_key();queue_sc.hw_params.hal_desc_sz=16;
 struct hal_rx_desc desc={0};struct qwx_rx_msdu_list list;
 TAILQ_INIT(&list);delivered=0;
 for(unsigned i=0;i<3;i++) {
  struct qwx_rx_msdu msdu={0};msdu.rx_desc=&desc;
  msdu.err_rel_src=HAL_WBM_REL_SRC_MODULE_REO;
  msdu.err_code=HAL_REO_DEST_RING_ERROR_CODE_DESC_ADDR_ZERO;
  msdu.m=m_gethdr(M_WAIT,MT_DATA);msdu.m->m_len=msdu.m->m_pkthdr.len=128;
  mpdu_error=i==0 ? 0 : i==1 ? EIO : EINVAL;
  qwx_dp_rx_wbm_err(&queue_sc,&msdu,&list);
  CHECK(msdu.m==NULL && delivered==1);
  CHECK(queue_sc.sc_ic.ic_if.if_ierrors==i);
 }
 /* Cleanup must release pending node ownership exactly once, including
  * a partially completed entry with no mbuf left. */
 releases=0;
 queue_sc.sc_vif.txmgmt.data[0].m=m_gethdr(M_WAIT,MT_DATA);
 queue_sc.sc_vif.txmgmt.data[0].ni=&queue_node;
 queue_sc.sc_vif.txmgmt.data[1].ni=&queue_node;
 queue_sc.sc_vif.txmgmt.cur=7;queue_sc.sc_vif.txmgmt.queued=2;
 qwx_vif_purge(&queue_sc);
 CHECK(releases==2 && !queue_sc.sc_vif.txmgmt.data[0].m && !queue_sc.sc_vif.txmgmt.data[0].ni);
 CHECK(!queue_sc.sc_vif.txmgmt.cur && !queue_sc.sc_vif.txmgmt.queued);
 qwx_vif_purge(&queue_sc);CHECK(releases==2);
 struct dp_tx_ring ring={0};queue_sc.hw_params.tx_ring_size=2;queue_sc.sc_dmat=&queue_tag;
 ring.data=mallocarray(2,sizeof(*ring.data),M_DEVBUF,M_WAITOK|M_ZERO);
 ring.data[0].m=m_gethdr(M_WAIT,MT_DATA);ring.data[0].ni=&queue_node;ring.data[1].ni=&queue_node;
 qwx_dp_tx_ring_free_tx_data(&queue_sc,&ring);CHECK(!ring.data && releases==4);
 qwx_dp_tx_ring_free_tx_data(&queue_sc,&ring);CHECK(releases==4);
}
