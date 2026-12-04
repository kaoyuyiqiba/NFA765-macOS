/* Real parser/observations/recovery action. No copied algorithm. GPL-2.0-only. */
#include "../build/test/qwx_diag_impl.c"
static struct qwx_softc sc;
static unsigned stops,inits;
static int init_error;
uint64_t nfa_diag_uptime(void) { return 5000000000ULL; }
int nfa_diag_init(struct ifnet *p) {(void)p;++inits;return init_error;}
void nfa_diag_stop(struct ifnet *p) {(void)p;++stops;}
#define CHECK(x) do{++*checks;if(!(x)){++*failures;qwzmac_log("FAIL TX diag %d: %s\n",__LINE__,#x);}}while(0)
void test_qwx_diag(int *checks,int *failures)
{
 static struct ieee80211_node rate_node;uint8_t index=255;uint16_t legacy=0;
 rate_node.ni_rates.rs_nrates=1;rate_node.ni_rates.rs_rates[0]=108;
 CHECK(!qwx_mac_hw_ratecode_to_legacy_rate(&rate_node,ATH11K_HW_RATE_OFDM_54M,WMI_RATE_PREAMBLE_OFDM,&index,&legacy));
 CHECK(legacy==108 && index==0);
 struct hal_tx_status ts={0};struct hal_wbm_release_ring desc={0};
 desc.info0=FIELD_PREP(HAL_WBM_RELEASE_INFO0_REL_SRC_MODULE,HAL_WBM_REL_SRC_MODULE_TQM);
 desc.info1=FIELD_PREP(HAL_WBM_RELEASE_INFO1_TRANSMIT_COUNT,7);
 desc.info2=HAL_WBM_RELEASE_INFO2_FIRST_MSDU;
 desc.info3=FIELD_PREP(HAL_WBM_RELEASE_INFO3_TID,5)|FIELD_PREP(HAL_WBM_RELEASE_INFO3_PEER_ID,2);
 desc.rate_stats.info0=HAL_TX_RATE_STATS_INFO0_VALID|
  FIELD_PREP(HAL_TX_RATE_STATS_INFO0_PKT_TYPE,HAL_TX_RATE_STATS_PKT_TYPE_11AX)|
  FIELD_PREP(HAL_TX_RATE_STATS_INFO0_BW,HAL_TX_RATE_STATS_BW_160)|
  FIELD_PREP(HAL_TX_RATE_STATS_INFO0_MCS,11)|FIELD_PREP(HAL_TX_RATE_STATS_INFO0_SGI,3);
 qwx_dp_tx_status_parse(&sc,&desc,&ts);
 CHECK(ts.flags & HAL_TX_STATUS_FLAGS_FIRST_MSDU);
 struct mbuf m={0};m.m_pkthdr.len=1500;
 struct qwx_tx_data data={.m=&m,.submitted_ns=4900000000ULL};
 qwx_tx_observe_completion(&sc,&data,&ts);
 CHECK(sc.flow_diag.tx_tqm_bytes==1500 && sc.flow_diag.tx_acked_bytes==1500);
 CHECK(sc.flow_diag.tx_retry_msdu==1 && sc.flow_diag.tx_retry_attempts==6);
 CHECK(sc.flow_diag.tx_try_hist[4]==1 && sc.flow_diag.tx_latency_hist[4]==1);
 CHECK(sc.flow_diag.tx_latency_max_ns==100000000 && !data.submitted_ns);
 CHECK(sc.flow_diag.tx_rate_valid==1 && sc.flow_diag.tx_pkt_type[4]==1);
 CHECK(sc.flow_diag.tx_bw[3]==1 && sc.flow_diag.tx_mcs[11]==1 && sc.flow_diag.tx_gi[3]==1);
 CHECK(sc.flow_diag.tx_tid[5]==1 && sc.flow_diag.last_tx_peer==2);
 /* Reused parser output must not retain FIRST_MSDU, rate or try count. */
 desc.info2=desc.info1=desc.rate_stats.info0=0;
 qwx_dp_tx_status_parse(&sc,&desc,&ts);
 CHECK(!ts.flags && !ts.rate_stats && !ts.try_cnt);
 ts.status=HAL_WBM_TQM_REL_REASON_CMD_REMOVE_TX;
 qwx_tx_observe_completion(&sc,&data,&ts);
 CHECK(sc.flow_diag.tx_tqm_bytes==3000 && sc.flow_diag.tx_acked_bytes==1500);
 CHECK(sc.flow_diag.tx_rate_invalid==1 && sc.flow_diag.tx_try_hist[0]==1);
 unsigned values[]={1,2,3,4,7,8,15,16,31,32,127};
 for(unsigned i=0;i<nitems(values);++i){ts.try_cnt=values[i];qwx_tx_observe_completion(&sc,&data,&ts);}
 CHECK(sc.flow_diag.tx_try_hist[1]==1 && sc.flow_diag.tx_try_hist[2]==1 && sc.flow_diag.tx_try_hist[3]==1);
 CHECK(sc.flow_diag.tx_try_hist[4]==3 && sc.flow_diag.tx_try_hist[5]==2 && sc.flow_diag.tx_try_hist[6]==2 && sc.flow_diag.tx_try_hist[7]==2);
 /* Boundary and unknown timestamp cannot underflow a duration. */
 data.submitted_ns=5000000001ULL;qwx_tx_observe_completion(&sc,&data,&ts);
 CHECK(sc.flow_diag.tx_latency_max_ns==100000000);
 desc.info0=FIELD_PREP(HAL_WBM_RELEASE_INFO0_REL_SRC_MODULE,HAL_WBM_REL_SRC_MODULE_FW);
 qwx_dp_tx_status_parse(&sc,&desc,&ts);CHECK(!ts.flags && !ts.rate_stats && !ts.try_cnt);
 /* Observe the actual completion hook with an outbound DMA copy, then
  * inject a changed DMA byte and an unsupported map. Never alter real I/O. */
 uint8_t frame[79]={0},bounce[79];frame[0]=8;frame[1]=1;
 memcpy(frame+24,"\xaa\xaa\x03\0\0\0\x08\0",8);
 frame[32]=0x45;frame[35]=47;frame[41]=6;
 frame[48]=192;frame[49]=168;frame[50]=50;frame[51]=240;
 frame[54]=0x14;frame[55]=0x51;frame[64]=0x50;frame[65]=0x10;
 struct mbuf *test=m_devget((char *)frame,sizeof(frame),0);CHECK(test!=NULL);
 memcpy(bounce,frame,sizeof(frame));struct bus_dmamap map={0};
 map._dm_loadtype=3;map._dm_flags=BUS_DMA_WRITE;map._dm_mbuf=test;
 map._dm_has_bounce=1;map._dm_bounce._ds_va=bounce;map._dm_bounce.ds_len=sizeof(bounce);map.dm_mapsize=sizeof(bounce);
 struct qwx_tx_data observed={.m=test,.map=&map,.submitted_ns=4900000000ULL};
 qwzmac_tx_debug_config(1,0xc0a832f0,5201);
 ts.status=HAL_WBM_TQM_REL_REASON_FRAME_ACKED;ts.try_cnt=2;
 qwx_tx_observe_completion(&sc,&observed,&ts);
 CHECK(sc.flow_diag.tx_dma_checks==1 && !sc.flow_diag.tx_dma_mismatches);
 CHECK(sc.flow_diag.tx_class_packets[1]==1 && sc.flow_diag.tx_class_retries[1]==1);
 CHECK(sc.flow_diag.tx_class_latency_hist[12]==1 && sc.flow_diag.tx_class_status[16]==1);
 bounce[78]^=1;observed.submitted_ns=4900000000ULL;qwx_tx_observe_completion(&sc,&observed,&ts);
 CHECK(sc.flow_diag.tx_dma_checks==2 && sc.flow_diag.tx_dma_mismatches==1);
 map._dm_flags=0;qwx_tx_observe_completion(&sc,&observed,&ts);CHECK(sc.flow_diag.tx_dma_unchecked==1);
 qwzmac_tx_debug_config(0,0,0);m_freem(test);
 /* Recovery start failures must unwind, just as the ioctl path does. */
 memset(&sc,0,sizeof(sc));sc.sc_ic.ic_if.if_softc=&sc;
 rw_init(&sc.ioctl_rwl,"diag-test");sc.sc_ic.ic_if.if_flags=IFF_UP;
 init_error=ENOMEM;inits=stops=0;qwx_init_task(&sc);
 CHECK(inits==1 && stops==1 && sc.phy_diag.recoveries==1);
 init_error=0;inits=stops=0;qwx_init_task(&sc);CHECK(inits==1 && !stops);
 sc.sc_ic.ic_if.if_flags=0;inits=stops=0;qwx_init_task(&sc);CHECK(!inits && !stops);
}
