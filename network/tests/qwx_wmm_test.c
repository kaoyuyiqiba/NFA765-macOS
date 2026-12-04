/* Exercise the production WMM serializer/worker with mocked transport only.
 * SPDX-License-Identifier: GPL-2.0-only */
#define qwx_wmi_alloc_mbuf wmm_test_alloc
#define qwx_wmi_cmd_send wmm_test_send
#define qwx_add_task wmm_test_add
#include "../adapter/wmm.c"
#include "../build/test/wmm_defaults_impl.c"
static struct qwx_softc sc;
static struct wmi_vdev_set_wmm_params_cmd sent;
static unsigned sends, schedules;
static int send_error, alloc_fail;
struct mbuf *wmm_test_alloc(size_t len)
{
    if (alloc_fail) return NULL;
    struct mbuf *m = m_gethdr(M_DONTWAIT, MT_DATA);
    if (!m) return NULL;
    MCLGET(m, M_DONTWAIT);
    if (!(m->m_flags & M_EXT)) { m_freem(m); return NULL; }
    m->m_len = m->m_pkthdr.len = len + sizeof(struct ath11k_htc_hdr) + sizeof(struct wmi_cmd_hdr);
    memset(mtod(m, void *), 0, m->m_len);
    return m;
}
int wmm_test_send(struct qwx_pdev_wmi *wmi, struct mbuf *m, uint32_t id)
{
    (void)wmi;
    if (id != WMI_VDEV_SET_WMM_PARAMS_CMDID) return EINVAL;
    ++sends;
    memcpy(&sent, mtod(m, uint8_t *) + sizeof(struct ath11k_htc_hdr) + sizeof(struct wmi_cmd_hdr), sizeof(sent));
    if (!send_error) m_freem(m); /* transfer ownership exactly like transport */
    return send_error;
}
void wmm_test_add(struct qwx_softc *p, struct taskq *q, struct task *t)
{
    (void)p; (void)q;
    if (t == &sc.wmm_task) ++schedules;
}
/* The real authentication action must apply defaults and propagate WMI
 * errors before station setup; only the other hardware actions are mocked. */
#define qwx_get_pdev_for_chan wmm_auth_pdev
#define qwx_wmi_vdev_set_param_cmd wmm_auth_setparam
#define qwx_recalculate_mgmt_rate wmm_auth_rate
#define qwx_mac_vdev_start wmm_auth_start
#define qwx_mac_station_add wmm_auth_station
struct qwx_pdev *wmm_auth_pdev(struct qwx_softc *p, struct ieee80211_channel *c)
{ (void)c; return &p->pdevs[0]; }
int wmm_auth_setparam(struct qwx_softc *p, uint32_t v, uint32_t d, uint32_t id, uint32_t value)
{ (void)p; (void)v; (void)d; (void)id; (void)value; return 0; }
void wmm_auth_rate(struct qwx_softc *p, struct ieee80211_node *ni, uint32_t v, uint32_t d)
{ (void)p; (void)ni; (void)v; (void)d; }
int wmm_auth_start(struct qwx_softc *p, struct qwx_vif *v, int d)
{ (void)p; (void)v; (void)d; return 0; }
static unsigned station_adds;
int wmm_auth_station(struct qwx_softc *p, struct qwx_vif *v, uint32_t d, struct ieee80211_node *ni)
{ (void)p; (void)v; (void)d; (void)ni; ++station_adds; return 0; }
#include "../build/test/wmm_auth_impl.c"
#define CHECK(x) do { ++*checks; if (!(x)) { ++*failures; \
    qwzmac_log("FAIL WMM %d: %s\n", __LINE__, #x); } } while (0)
void test_qwx_wmm(int *checks, int *failures)
{
    /* Numeric constants independently compiled from pinned Linux wmi.h. */
    CHECK(WMI_VDEV_SET_WMM_PARAMS_CMDID == 20493 && WMI_TAG_VDEV_SET_WMM_PARAMS_CMD == 199);
    CHECK(sizeof(struct qwzmac_flow_diagnostics) == 2264);
    memset(&sc, 0, sizeof(sc));
    struct ieee80211com *ic = &sc.sc_ic;
    ic->ic_softc = &sc;
    sc.sc_vif.vdev_id = 3; sc.allocated_vdev_map = 1U << 3;
    ic->ic_channels[36].ic_flags = IEEE80211_CHAN_A;
    qwx_wmm_defaults(&sc, &ic->ic_channels[36]);
    CHECK(ic->ic_edca_updtcount == -1);
    CHECK(ic->ic_edca_ac[EDCA_AC_BE].ac_ecwmin == 4);
    CHECK(!qwx_wmm_apply(&sc) && sends == 1);
    CHECK(sizeof(sent) == 124 && sent.vdev_id == 3 && sent.wmm_param_type == 0);
    CHECK(FIELD_GET(WMI_TLV_TAG, sent.tlv_header) == WMI_TAG_VDEV_SET_WMM_PARAMS_CMD);
    CHECK(FIELD_GET(WMI_TLV_LEN, sent.tlv_header) == 120);
    CHECK(sent.wmm_params[0].cwmin == 15 && sent.wmm_params[0].cwmax == 1023 && sent.wmm_params[0].aifs == 3);
    CHECK(sent.wmm_params[1].aifs == 7 && sent.wmm_params[2].txoplimit == 94 && sent.wmm_params[3].txoplimit == 47);
    CHECK(sc.flow_diag.wmm_commands == 1 && sc.flow_diag.wmm_source == 1);
    /* Four deliberately distinct AP ACs expose ordering, exponent and
     * TXOP conversion errors; compare all 24 fields plus nested headers. */
    for (unsigned i = 0; i < 4; ++i) {
        ic->ic_edca_ac[i] = (struct ieee80211_edca_ac_params){i+1, i+5, i+2, 17+i, i&1};
    }
    ic->ic_edca_updtcount = 9;
    CHECK(!qwx_wmm_apply(&sc));
    const unsigned order[] = {EDCA_AC_BE, EDCA_AC_BK, EDCA_AC_VI, EDCA_AC_VO};
    for (unsigned i = 0; i < 4; ++i) {
        unsigned a = order[i];
        CHECK(sent.wmm_params[i].cwmin == (1U << (a+1))-1);
        CHECK(sent.wmm_params[i].cwmax == (1U << (a+5))-1);
        CHECK(sent.wmm_params[i].aifs == a+2);
        CHECK(sent.wmm_params[i].txoplimit == 17+a);
        CHECK(sent.wmm_params[i].acm == (a&1) && !sent.wmm_params[i].no_ack);
        CHECK(FIELD_GET(WMI_TLV_TAG, sent.wmm_params[i].tlv_header) == WMI_TAG_VDEV_SET_WMM_PARAMS_CMD &&
            FIELD_GET(WMI_TLV_LEN, sent.wmm_params[i].tlv_header) == 24);
    }
    CHECK(sc.flow_diag.wmm_source == 2 && sc.flow_diag.wmm_txop[3] == 20);
    /* Reject invalid ACs before allocating/sending; don't overwrite last
     * successful state on invalid input, allocation or transport failure. */
    unsigned before = sends;
    ic->ic_edca_ac[0].ac_ecwmin = 16;
    CHECK(qwx_wmm_apply(&sc) == EINVAL && sends == before);
    ic->ic_edca_ac[0].ac_ecwmin = 1;
    alloc_fail = 1; CHECK(qwx_wmm_apply(&sc) == ENOMEM && sends == before); alloc_fail = 0;
    send_error = EAGAIN; CHECK(qwx_wmm_apply(&sc) == EAGAIN && sends == before+1); send_error = 0;
    CHECK(sc.flow_diag.wmm_commands == 2 && sc.flow_diag.wmm_failures == 3 && sc.flow_diag.wmm_txop[3] == 20);
    CHECK(!qwx_wmm_apply(&sc) && !sc.flow_diag.wmm_last_error);
    /* Beacon callbacks schedule work but never send synchronously. */
    before = sends; ic->ic_state = IEEE80211_S_ASSOC;
    qwx_updateedca(ic); CHECK(!schedules && sends == before);
    ic->ic_state = sc.ns_nstate = IEEE80211_S_RUN;
    sc.sc_vif.is_up = 1; ic->ic_if.if_flags = IFF_RUNNING;
    qwx_updateedca(ic); CHECK(schedules == 1 && sends == before);
    /* Stale state, stop and missing VDEV must not issue a command. */
    refcnt_init(&sc.task_refs); refcnt_take(&sc.task_refs);
    sc.ns_nstate = IEEE80211_S_SCAN; qwx_wmm_task(&sc); CHECK(sends == before);
    refcnt_take(&sc.task_refs); sc.ns_nstate = IEEE80211_S_RUN;
    sc.sc_flags |= 1U << ATH11K_FLAG_CRASH_FLUSH;
    qwx_wmm_task(&sc); CHECK(sends == before);
    CHECK(qwx_wmm_apply(&sc) == ESHUTDOWN && sends == before);
    sc.sc_flags = 0; sc.allocated_vdev_map = 0;
    CHECK(qwx_wmm_apply(&sc) == ESHUTDOWN && sends == before);
    sc.allocated_vdev_map = 1U << 3;
    refcnt_take(&sc.task_refs); qwx_wmm_task(&sc); CHECK(sends == before+1);
    /* New AP can reuse the same update count; defaults must invalidate it. */
    ic->ic_curmode = IEEE80211_MODE_11B;
    qwx_wmm_defaults(&sc, &ic->ic_channels[1]);
    CHECK(ic->ic_edca_updtcount == -1 && ic->ic_edca_ac[EDCA_AC_BE].ac_ecwmin == 5);
    ic->ic_curmode = IEEE80211_MODE_11AX;
    qwx_wmm_defaults(&sc, &ic->ic_channels[1]);
    CHECK(ic->ic_edca_ac[EDCA_AC_BE].ac_ecwmin == 4);
    struct ieee80211_node ni = {0};
    ni.ni_chan = &ic->ic_channels[36]; ic->ic_bss = &ni;
    ic->ic_edca_updtcount = 9; ic->ic_edca_ac[EDCA_AC_BE].ac_aifsn = 15;
    before = sends;
    CHECK(qwx_auth(&sc) == 0);
    CHECK(sends == before+1 && station_adds == 1);
    CHECK(ic->ic_edca_updtcount == -1 && sent.wmm_params[0].aifs == 3);
    send_error = EAGAIN; before = sends;
    CHECK(qwx_auth(&sc) == EAGAIN);
    CHECK(sends == before+1 && station_adds == 1);
    send_error = 0;

}
