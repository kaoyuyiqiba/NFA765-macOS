/* Real native TX, QoS trimming, DMA, descriptor and trace hooks; no hardware. */
#include "../build/test/qwx_data_tx_impl.c"
#undef bus_dmamap_sync
void bus_dmamap_sync(bus_dma_tag_t,bus_dmamap_t,bus_addr_t,bus_size_t,int);
static unsigned prewrites,postwrites,begin_pre;
void nfa_data_sync(bus_dma_tag_t t,bus_dmamap_t m,bus_addr_t o,bus_size_t n,int flags)
{prewrites+=!!(flags&BUS_DMASYNC_PREWRITE);postwrites+=!!(flags&BUS_DMASYNC_POSTWRITE);bus_dmamap_sync(t,m,o,n,flags);}
static struct qwx_softc sc;
static struct ieee80211_node node;
static struct qwx_tx_data slots[4];
static struct bus_dma_tag tag={0,0xffffffffUL};
static struct ath11k_hw_tcl2wbm_rbm_map rbm[1]={{0,0,HAL_RX_BUF_RBM_WBM_IDLE_DESC_LIST}};
static struct ath11k_hw_hal_params params;
static struct ath11k_hw_ops ops;
static uint8_t descriptor[sizeof(struct hal_tlv_hdr)+sizeof(struct hal_tcl_data_cmd)];
static unsigned begins,ends,fail_descriptor,published;
uint64_t nfa_data_time(void){return 123456789;}
void nfa_data_begin(struct qwx_softc *s,struct hal_srng *r){(void)s;(void)r;++begins;begin_pre=prewrites;}
void nfa_data_end(struct qwx_softc *s,struct hal_srng *r){(void)s;(void)r;++ends;}
void *nfa_data_next(struct qwx_softc *s,struct hal_srng *r){(void)s;(void)r;return fail_descriptor?NULL:descriptor;}
void nfa_data_timer(struct qwx_softc *s,struct hal_srng *r,struct qwx_hp_update_timer *t){(void)r;(void)t;published=s->dp.tx_ring[0].data[0].tx_debug.packet_id!=0;}
#define CHECK(x) do{++*checks;if(!(x)){++*failures;qwzmac_log("FAIL data TX %d: %s\n",__LINE__,#x);}}while(0)
void test_qwx_data_tx(int *checks,int *failures)
{
 memset(&sc,0,sizeof(sc));memset(slots,0,sizeof(slots));memset(&ops,0,sizeof(ops));memset(&params,0,sizeof(params));
 params.tcl2wbm_rbm_map=rbm;sc.hw_params.hal_params=&params;sc.hw_params.hw_ops=&ops;sc.hw_params.max_tx_ring=1;sc.hw_params.tx_ring_size=4;
 sc.sc_dmat=&tag;sc.dp.tx_ring[0].data=slots;sc.dp.tx_ring[0].tcl_data_ring.ring_id=0;
 for(unsigned i=0;i<4;++i)CHECK(!bus_dmamap_create(&tag,2048,1,2048,0,BUS_DMA_WAITOK|BUS_DMA_ALLOCNOW,&slots[i].map));
 /* QoS native input has a separate header mbuf, as M_PREPEND may produce. */
 uint8_t h[26]={0x88,1};h[24]=5;h[22]=0x30;h[23]=0x12;
 uint8_t body[64];memcpy(body,"\xaa\xaa\x03\0\0\0\x08\0",8);for(unsigned i=8;i<sizeof(body);++i)body[i]=i;
 struct mbuf *m=m_devget((char *)h,sizeof(h),0);m->m_next=m_devget((char *)body,sizeof(body),0);m->m_pkthdr.len+=sizeof(body);
 struct qwzmac_tx_stamp stamp={.packet_id=1,.stage=QWZ_TX_PRE,.dequeue_ns=5};sc.tx_trace.enabled=1;
 CHECK(!nfa_data_tx(&sc,&sc.sc_vif,0,&node,m,&stamp));
 CHECK(prewrites==1 && begin_pre==1 && !postwrites);
 CHECK(begins==1 && ends==1 && published && slots[0].m && slots[0].ni==&node);
 CHECK(sc.dp.tx_ring[0].queued==1 && sc.flow_diag.tx_submitted[0]==1);
 CHECK(slots[0].m->m_pkthdr.len==88 && !(mtod(slots[0].m,uint8_t *)[0]&0x80));
 uint8_t actual[88];m_copydata(slots[0].m,0,sizeof(actual),actual);CHECK(!memcmp(actual+24,body,sizeof(body)));
 CHECK(!memcmp(slots[0].map->_dm_bounce._ds_va,actual,sizeof(actual)));
 struct hal_tcl_data_cmd *cmd=(void *)(descriptor+sizeof(struct hal_tlv_hdr));
 CHECK(FIELD_GET(HAL_TCL_DATA_CMD_INFO2_TID,cmd->info2)==5);
 CHECK(FIELD_GET(HAL_TCL_DATA_CMD_INFO0_ENCAP_TYPE,cmd->info0)==HAL_TCL_ENCAP_TYPE_NATIVE_WIFI);
 CHECK(FIELD_GET(HAL_TCL_DATA_CMD_INFO1_DATA_LEN,cmd->info1)==88 && (cmd->info2&HAL_TCL_DATA_CMD_INFO2_TID_OVERWRITE));
 CHECK(sc.tx_trace.events==1 && sc.tx_trace.ring[0].packet.submit_ns==123456789);
 bus_dmamap_sync(&tag,slots[0].map,0,88,BUS_DMASYNC_POSTWRITE);bus_dmamap_unload(&tag,slots[0].map);m_freem(slots[0].m);slots[0].m=NULL;slots[0].ni=NULL;sc.dp.tx_ring[0].queued=0;
 /* Descriptor exhaustion returns ownership to CPU and leaves no mapped mbuf. */
 fail_descriptor=1;m=m_devget((char *)h,sizeof(h),0);stamp.packet_id=2;
 CHECK(nfa_data_tx(&sc,&sc.sc_vif,0,&node,m,&stamp)==ENOMEM);
 CHECK(prewrites==2 && postwrites==1 && begin_pre==2);
 CHECK(!slots[1].m && !slots[1].map->dm_mapsize && !slots[1].map->_dm_mbuf && sc.dp.tx_ring[0].queued==0);
 /* Existing crash-flush and full-ring error ownership must remain valid. */
 fail_descriptor=0;sc.sc_flags=1<<ATH11K_FLAG_CRASH_FLUSH;m=m_devget((char *)h,sizeof(h),0);
 CHECK(nfa_data_tx(&sc,&sc.sc_vif,0,&node,m,&stamp)==ESHUTDOWN);sc.sc_flags=0;
 sc.dp.tx_ring[0].queued=4;m=m_devget((char *)h,sizeof(h),0);CHECK(nfa_data_tx(&sc,&sc.sc_vif,0,&node,m,&stamp)==ENOSPC);
 for(unsigned i=0;i<4;++i)bus_dmamap_destroy(&tag,slots[i].map);
}
