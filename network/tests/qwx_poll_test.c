/* Actual production RX poll, including continuation, purge, refill and MSI repoll.
 * GPL-2.0-only. HAL IO and final packet delivery are the test boundary. */
#include "../build/test/qwx_poll_impl.c"
static struct qwx_softc sc;
static struct bus_dma_tag tag={0,0xffffffffUL};
static const struct ath11k_hw_hal_params hal_params={0};
static struct hal_reo_dest_ring descriptors[140];
static unsigned count, cursor, delivered, refilled, requests, requested_at;
static int permit_repoll;
void nfa_poll_begin(struct qwx_softc *d,struct hal_srng *s) {(void)d;(void)s;}
void nfa_poll_end(struct qwx_softc *d,struct hal_srng *s) {(void)d;(void)s;}
uint32_t *nfa_poll_next(struct qwx_softc *d,struct hal_srng *s)
{(void)d;(void)s;return cursor<count ? (uint32_t *)&descriptors[cursor++]:NULL;}
uint32_t nfa_poll_available(struct qwx_softc *d,struct hal_srng *s,int x)
{(void)d;(void)s;(void)x;return count-cursor;}
int qwzmac_pci_intr_reschedule(void)
{++requests;requested_at=cursor;return permit_repoll;}
void nfa_poll_deliver(struct qwx_softc *d,struct qwx_rx_msdu_list *list,int id)
{(void)d;(void)id;struct qwx_rx_msdu *m;while((m=TAILQ_FIRST(list))){TAILQ_REMOVE(list,m,entry);++delivered;m_freem(m->m);m->m=NULL;}}
int nfa_poll_refill(struct qwx_softc *d,int id,struct dp_rxdma_ring *r,int n,int rbm)
{(void)d;(void)id;(void)r;(void)rbm;refilled+=n;return 0;}
static void setup(unsigned n)
{
 memset(&sc,0,sizeof(sc));memset(descriptors,0,sizeof(descriptors));
 sc.sc_dmat=&tag;sc.num_radios=1;sc.hw_params.hal_params=&hal_params;
 sc.rx_poll_budget=64;
 struct dp_rxdma_ring *r=&sc.pdev_dp.rx_refill_buf_ring;
 r->bufs_max=n;r->rx_data=mallocarray(n,sizeof(*r->rx_data),M_DEVBUF,M_WAITOK|M_ZERO);
 for(unsigned i=0;i<n;++i){
  bus_dmamap_create(&tag,DP_RX_BUFFER_SIZE,1,DP_RX_BUFFER_SIZE,0,0,&r->rx_data[i].map);
  r->rx_data[i].m=m_gethdr(M_DONTWAIT,MT_DATA);
  descriptors[i].buf_addr_info.info1=FIELD_PREP(BUFFER_ADDR_INFO1_SW_COOKIE,FIELD_PREP(DP_RXDMA_BUF_COOKIE_BUF_ID,i));
  descriptors[i].info0=FIELD_PREP(HAL_REO_DEST_RING_INFO0_PUSH_REASON,HAL_REO_DEST_RING_PUSH_REASON_ROUTING_INSTRUCTION);
 }
 count=n;cursor=delivered=refilled=requests=requested_at=0;permit_repoll=1;
}
static void cleanup(void)
{
 struct dp_rxdma_ring *r=&sc.pdev_dp.rx_refill_buf_ring;
 for(unsigned i=0;i<count;++i){if(r->rx_data[i].m)m_freem(r->rx_data[i].m);bus_dmamap_destroy(&tag,r->rx_data[i].map);}
 free(r->rx_data,M_DEVBUF,count*sizeof(*r->rx_data));
}
#define CHECK(c) do{++*checks;if(!(c)){++*failures;qwzmac_log("FAIL RX poll %d: %s\n",__LINE__,#c);}}while(0)
void test_qwx_poll(int *checks,int *failures)
{
 setup(130);
 sc.rx_poll_budget=0;
 CHECK(qwx_dp_process_rx(&sc,0,0)==130 && !requests && delivered==130);cleanup();
 setup(130);sc.rx_poll_budget=16;
 CHECK(qwx_dp_process_rx(&sc,0,0)==16 && requests==1 && delivered==16);cleanup();
 setup(130);
 CHECK(qwx_dp_process_rx(&sc,0,0)==64 && cursor==64 && requests==1);
 CHECK(delivered==64 && refilled==64 && sc.flow_diag.rx_budget_yields==1);
 CHECK(qwx_dp_process_rx(&sc,0,0)==64 && cursor==128 && requests==2);
 CHECK(qwx_dp_process_rx(&sc,0,0)==2 && cursor==130 && requests==2);
 CHECK(delivered==130 && refilled==130);
 CHECK(qwx_dp_process_rx(&sc,0,0)==0 && requests==2);cleanup();
 /* The 64th complete MSDU is followed by a chain at the boundary. The
  * boundary after 64 completed MSDUs must not cut that chain in half. */
 setup(68);
 descriptors[63].rx_msdu_info.info0=RX_MSDU_DESC_INFO0_MSDU_CONTINUATION;
 descriptors[64].rx_msdu_info.info0=RX_MSDU_DESC_INFO0_MSDU_CONTINUATION;
 CHECK(qwx_dp_process_rx(&sc,0,0)==64 && cursor==66 && requested_at==66);
 CHECK(delivered==66 && refilled==66);
 CHECK(qwx_dp_process_rx(&sc,0,0)==2 && delivered==68);cleanup();
 /* Outside a live IRQ, scheduling is unavailable: drain rather than leave
  * descriptors waiting forever for a consumed MSI. */
 setup(130);permit_repoll=0;
 CHECK(qwx_dp_process_rx(&sc,0,0)==130 && delivered==130 && refilled==130);
 CHECK(sc.flow_diag.rx_budget_yields==0);cleanup();
 setup(130);
 CHECK(qwx_dp_process_rx(&sc,0,1)==130 && cursor==130);
 CHECK(requests==0 && delivered==0 && refilled==0);cleanup();
 setup(64);CHECK(qwx_dp_process_rx(&sc,0,0)==64 && requests==1);
 CHECK(qwx_dp_process_rx(&sc,0,0)==0 && requests==1);cleanup();
 setup(1);CHECK(qwx_dp_process_rx(&sc,0,0)==1 && requests==0);cleanup();
}
