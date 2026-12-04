/* Real monitor/refill entry points with absent, partial, live and freed rings.
 * Reproduces the 0.3.2 panic state without loading kernel code.
 * SPDX-License-Identifier: GPL-2.0-only */
#include "../build/test/qwx_rx_impl.c"
static struct qwx_softc sc;
static struct bus_dma_tag tag={0,0xffffffffUL};
static unsigned hal_calls, available;
static uint32_t descriptor[4];
static int mapped_id;
static int mac_to_ring(struct ath11k_hw_params *hw,int id)
{ (void)hw; (void)id; return mapped_id; }
static const struct ath11k_hw_ops ops={.mac_id_to_srng_id=mac_to_ring};
static const struct ath11k_hw_hal_params hal_params={0};
void qwx_hal_srng_access_begin(struct qwx_softc *d,struct hal_srng *s)
{ (void)d; (void)s; ++hal_calls; }
void qwx_hal_srng_access_end(struct qwx_softc *d,struct hal_srng *s)
{ (void)d; (void)s; ++hal_calls; }
uint32_t *qwx_hal_srng_src_peek(struct qwx_softc *d,struct hal_srng *s)
{ (void)d; (void)s; ++hal_calls; return available ? descriptor : NULL; }
uint32_t *qwx_hal_srng_src_get_next_entry(struct qwx_softc *d,struct hal_srng *s)
{ (void)d; (void)s; ++hal_calls; if (!available) return NULL; --available; return descriptor; }
uint32_t qwx_hal_srng_src_num_free(struct qwx_softc *d,struct hal_srng *s,int sync)
{ (void)d; (void)s; (void)sync; ++hal_calls; return available; }
#define CHECK(c) do { ++*checks; if (!(c)) { ++*failures; \
 qwzmac_log("FAIL RX ring %d: %s\n",__LINE__,#c); } } while (0)
void test_qwx_rx_rings(int *checks,int *failures)
{
 struct dp_rxdma_ring *ring=&sc.pdev_dp.rx_mon_status_refill_ring[0];
 struct mbuf_list ml=MBUF_LIST_INITIALIZER();
 struct qwx_dmamem memory={0};
 struct mbuf *m;
 int idx=-99;
 memset(&sc,0,sizeof(sc)); sc.sc_dmat=&tag;
 sc.num_radios=1; sc.hw_params.num_rxmda_per_pdev=1;
 sc.hw_params.hw_ops=&ops; sc.hw_params.hal_params=&hal_params;
 /* Omitted monitor ring; ring_id=0 may point at an unrelated live SRNG. */
 sc.hal.srng_list[0].initialized=1;
 memset(ring->freemap,0xff,sizeof(ring->freemap));
 CHECK(qwx_next_free_rxbuf_idx(ring)==-1);
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,0,&ml,0)==0);
 CHECK(qwx_dp_rx_alloc_mon_status_buf(&sc,ring,&idx)==NULL && idx==-99);
 CHECK(qwx_dp_rxbufs_replenish(&sc,0,ring,1,0)==0);
 CHECK(hal_calls==0);
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,-1,&ml,0)==0);
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,1,&ml,0)==0);
 mapped_id=-1; CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,0,&ml,0)==0);
 mapped_id=nitems(sc.pdev_dp.rx_mon_status_refill_ring);
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,0,&ml,0)==0 && hal_calls==0);
 mapped_id=0;
 ring->rx_data=mallocarray(1,sizeof(*ring->rx_data),M_DEVBUF,M_WAITOK|M_ZERO);
 ring->bufs_max=1;
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,0,&ml,0)==0 && hal_calls==0);
 ring->refill_buf_ring.mem=&memory; ring->refill_buf_ring.vaddr=descriptor;
 ring->refill_buf_ring.size=sizeof(descriptor);
 ring->refill_buf_ring.ring_id=nitems(sc.hal.srng_list);
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,0,&ml,0)==0 && hal_calls==0);
 ring->refill_buf_ring.ring_id=5;
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,0,&ml,0)==0 && hal_calls==0);
 sc.hal.srng_list[5].initialized=1;
 /* Bitmap padding must never produce an index past rx_data[bufs_max]. */
 clrbit(ring->freemap,0);
 CHECK(qwx_next_free_rxbuf_idx(ring)==-1);
 setbit(ring->freemap,0);
 CHECK(qwx_next_free_rxbuf_idx(ring)==0);
 ring->bufs_max=sizeof(ring->freemap)*8+1;
 CHECK(qwx_next_free_rxbuf_idx(ring)==-1);
 ring->bufs_max=1;
 /* A partially initialized entry has no DMA map yet. */
 CHECK(qwx_dp_rx_alloc_mon_status_buf(&sc,ring,&idx)==NULL);
 CHECK(bus_dmamap_create(&tag,DP_RX_BUFFER_SIZE,1,DP_RX_BUFFER_SIZE,0,0,
  &ring->rx_data[0].map)==0);
 /* A valid live ring still receives/refills; do not disable ordinary RX. */
 available=1; memset(descriptor,0,sizeof(descriptor));
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,0,&ml,0)==1);
 CHECK(ring->rx_data[0].m!=NULL && ring->rx_data[0].map->dm_nsegs==1);
 CHECK(qwx_next_free_rxbuf_idx(ring)==-1);
 m=ring->rx_data[0].m;
 ((struct hal_tlv_hdr *)ring->rx_data[0].map->_dm_bounce._ds_va)->tl=
  FIELD_PREP(HAL_TLV_HDR_TAG,HAL_RX_STATUS_BUFFER_DONE);
 available=1;
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,0,&ml,0)==1);
 struct mbuf *received=ml_dequeue(&ml);
 CHECK(received==m); m_freem(received);
 CHECK(ring->rx_data[0].m!=NULL && ring->rx_data[0].map->dm_nsegs==1);
 qwx_dp_rxdma_buf_ring_free(&sc,ring);
 CHECK(ring->rx_data==NULL && ring->bufs_max==0);
 unsigned before=hal_calls;
 CHECK(qwx_dp_rx_reap_mon_status_ring(&sc,0,&ml,0)==0 && hal_calls==before);
 CHECK(qwx_dp_rxbufs_replenish(&sc,0,ring,1,0)==0 && hal_calls==before);
 CHECK(qwx_dp_rx_alloc_mon_status_buf(&sc,ring,&idx)==NULL);
 /* Regular refill follows the same ownership and bounded-index contract. */
 ring->rx_data=mallocarray(1,sizeof(*ring->rx_data),M_DEVBUF,M_WAITOK|M_ZERO);
 ring->bufs_max=1;
 CHECK(bus_dmamap_create(&tag,DP_RX_BUFFER_SIZE,1,DP_RX_BUFFER_SIZE,0,0,
  &ring->rx_data[0].map)==0);
 available=1; CHECK(qwx_dp_rxbufs_replenish(&sc,0,ring,1,0)==0);
 CHECK(sc.flow_diag.rx_refill_requested==1 && sc.flow_diag.rx_refill_posted==1);
 CHECK(sc.flow_diag.rx_refill_shortfalls==0);
 /* Available HW descriptor but no free software ownership slot: record partial. */
 available=1; CHECK(qwx_dp_rxbufs_replenish(&sc,0,ring,1,0)==0);
 CHECK(sc.flow_diag.rx_refill_requested==2 && sc.flow_diag.rx_refill_posted==1);
 CHECK(sc.flow_diag.rx_refill_shortfalls==1);
 /* A selected free slot whose map is already loaded fails without ownership transfer. */
 setbit(ring->freemap,0); struct mbuf *saved=ring->rx_data[0].m; ring->rx_data[0].m=NULL;
 available=1; CHECK(qwx_dp_rxbufs_replenish(&sc,0,ring,1,0)==ENOBUFS);
 CHECK(sc.flow_diag.rx_refill_requested==3 && sc.flow_diag.rx_refill_posted==1);
 CHECK(sc.flow_diag.rx_refill_shortfalls==2);
 ring->rx_data[0].m=saved;clrbit(ring->freemap,0);
 CHECK(ring->rx_data[0].m!=NULL && qwx_next_free_rxbuf_idx(ring)==-1);
 qwx_dp_rxdma_buf_ring_free(&sc,ring);
}
