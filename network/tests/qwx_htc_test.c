/* Real qwz HTC ownership through completion, reset and send failures.
 * Hardware submission/completion are substituted; DMA + mbufs are real compat.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include "../build/test/qwx_htc_impl.c"

void qwx_ce_stop_shadow_timers(struct qwx_softc *sc) { (void)sc; }
static int send_error, submitted, owner_missing;
static unsigned ce_received;
int qwx_ce_per_engine_service(struct qwx_softc *dev, uint16_t id)
{ (void)dev; (void)id; ++ce_received; return 1; }
static struct qwx_tx_data *completed;
static struct qwx_softc sc;
static struct bus_dma_tag tag = {0, 0xffffffffUL};
static struct qwx_tx_data tx;
static struct { struct qwx_ce_ring ring; void *context; } storage;
#define ring storage.ring

void qwx_htc_prepare_tx_mbuf(struct qwx_htc_ep *ep, struct mbuf *m)
{ (void)ep; (void)m; }
int qwx_ce_send(struct qwx_softc *dev, struct mbuf *m, uint8_t pipe, uint16_t eid)
{
    (void)dev; (void)pipe; (void)eid;
    ++submitted;
    if (tx.m != m) ++owner_missing;
    return send_error;
}
struct qwx_tx_data *qwx_ce_completed_send_next(struct qwx_ce_pipe *pipe)
{
    (void)pipe;
    struct qwx_tx_data *p = completed;
    completed = NULL;
    return p;
}
void qwx_ce_poll_send_completed(struct qwx_softc *dev, uint8_t pipe)
{ (void)dev; (void)pipe; }

#define CHECK(c) do { ++*checks; if (!(c)) { ++*failures; \
    qwzmac_log("FAIL HTC %d: %s\n", __LINE__, #c); } } while (0)

static struct mbuf *packet(void)
{
    struct mbuf *m = m_gethdr(M_WAIT, MT_DATA);
    m->m_len = m->m_pkthdr.len = 32;
    memset(mtod(m, void *), 0, 32);
    return m;
}

void test_qwx_htc(int *checks, int *failures)
{
    memset(&sc, 0, sizeof(sc));
    /* Real single-MSI gate must deliver HTC/WMI completions, then stop
     * delivering them after masking; multi-MSI keeps the same semantics. */
    sc.ce.ce_pipe[1].sc = &sc;
    sc.ce.ce_pipe[1].pipe_num = 1;
    set_bit(ATH11K_FLAG_CE_IRQ_ENABLED, sc.sc_flags);
    for (unsigned multi=0;multi<2;++multi) {
        if (multi) set_bit(ATH11K_FLAG_MULTI_MSI_VECTORS, sc.sc_flags);
        qwx_pcic_ce_irq_enable(&sc,1);
        unsigned before=ce_received;
        qwx_ce_intr(&sc.ce.ce_pipe[1]);
        CHECK(ce_received==before+1);
        qwx_pcic_ce_irq_disable(&sc,1);
        qwx_ce_intr(&sc.ce.ce_pipe[1]);
        CHECK(ce_received==before+1);
    }
    memset(&sc, 0, sizeof(sc));
    memset(&tx, 0, sizeof(tx));
    memset(&ring, 0, sizeof(ring));
    sc.sc_dmat = &tag;
    sc.htc.sc = &sc;
    sc.htc.target_credit_size = 256;
    sc.hw_params.ce_count = 1;
    sc.hw_params.credit_flow = 1;
    sc.hw_params.num_rxmda_per_pdev = 1;
    sc.ce.ce_pipe[0].sc = &sc;
    sc.ce.ce_pipe[0].src_ring = &ring;
    ring.nentries = 1;
    ring.per_transfer_context[0] = &tx;
    CHECK(bus_dmamap_create(&tag, 512, 1, 512, 0, 0, &tx.map) == 0);
    for (int cycle = 0; cycle < 4; ++cycle) {
        struct mbuf *m = packet();
        CHECK(qwx_htc_send(&sc.htc, 0, m) == 0);
        CHECK(tx.m == m && owner_missing == 0);
        if (cycle & 1) {
            completed = &tx;
            CHECK(qwx_ce_tx_process_cb(&sc.ce.ce_pipe[0]) == 0);
        } else {
            /* A live device may still own this transfer: no blind unmap. */
            sc.nfa_ce_live = 1;
            qwx_ce_cleanup_pipes(&sc);
            CHECK(tx.m == m && tx.map->dm_nsegs == 1);
            /* Device reset has stopped DMA; no completion will arrive. */
            sc.nfa_ce_live = 0;
            qwx_ce_cleanup_pipes(&sc);
        }
        CHECK(tx.m == NULL && tx.map->dm_nsegs == 0);
        qwx_ce_cleanup_pipes(&sc); /* idempotent */
    }
    /* Hardware rejects submission: unload, return ownership to caller. */
    struct mbuf *m = packet();
    send_error = ENOBUFS;
    CHECK(qwx_htc_send(&sc.htc, 0, m) == ENOBUFS);
    CHECK(tx.m == NULL && tx.map->dm_nsegs == 0);
    m_freem(m);
    send_error = 0;
    /* Force the observed map-load failure; caller must still own new m. */
    struct mbuf *old = packet();
    CHECK(bus_dmamap_load_mbuf(&tag, tx.map, old, BUS_DMA_WRITE) == 0);
    m = packet();
    int before = submitted;
    sc.htc.endpoint[0].tx_credit_flow_enabled = 1;
    sc.htc.endpoint[0].tx_credits = 7;
    CHECK(qwx_htc_send(&sc.htc, 0, m) == EINVAL);
    CHECK(submitted == before && sc.htc.endpoint[0].tx_credits == 7);
    CHECK(m->m_len == 32); /* ASan catches premature free here */
    m_freem(m);
    /* The real HTT caller also frees exactly once after a map-load error. */
    CHECK(qwx_dp_tx_htt_h2t_ppdu_stats_req(&sc, 0, 0) == EINVAL);
    CHECK(sc.htc.endpoint[0].tx_credits == 7 && submitted == before);
    bus_dmamap_unload(&tag, tx.map);
    m_freem(old);
    /* Insufficient credits: never submit or consume the caller's packet. */
    sc.htc.endpoint[0].tx_credits = 0;
    m = packet();
    CHECK(qwx_htc_send(&sc.htc, 0, m) == EAGAIN);
    CHECK(m->m_len == 32 && tx.map->dm_nsegs == 0);
    m_freem(m);
    bus_dmamap_destroy(&tag, tx.map);
}
