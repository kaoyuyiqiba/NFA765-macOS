/* NFA765 WMM configuration, following Linux v6.6 ath11k conf_tx and
 * ath11k_wmi_send_wmm_update_cmd_tlv. SPDX-License-Identifier: GPL-2.0-only */
#include "internal.h"

struct mbuf *qwx_wmi_alloc_mbuf(size_t);
int qwx_wmi_cmd_send(struct qwx_pdev_wmi *, struct mbuf *, uint32_t);
void qwx_add_task(struct qwx_softc *, struct taskq *, struct task *);

/* net80211 stores ECW exponents and TXOP in 32 us units. WMI wants actual
 * CW values and the SAME TXOP units as Linux ieee80211_tx_queue_params.
 * WMI order is BE/BK/VI/VO; never use mac80211's VO/VI/BE/BK enum order. */
static int
qwx_wmm_build(struct wmi_vdev_set_wmm_params_cmd *cmd, uint32_t vdev_id,
    const struct ieee80211_edca_ac_params ac[EDCA_NUM_AC])
{
    static const unsigned order[] = { EDCA_AC_BE, EDCA_AC_BK,
        EDCA_AC_VI, EDCA_AC_VO };
    memset(cmd, 0, sizeof(*cmd));
    cmd->tlv_header = FIELD_PREP(WMI_TLV_TAG, WMI_TAG_VDEV_SET_WMM_PARAMS_CMD) |
        FIELD_PREP(WMI_TLV_LEN, sizeof(*cmd) - TLV_HDR_SIZE);
    cmd->vdev_id = vdev_id;
    for (unsigned i = 0; i < nitems(order); ++i) {
        const struct ieee80211_edca_ac_params *a = &ac[order[i]];
        struct wmi_wmm_params *p = &cmd->wmm_params[i];
        if (a->ac_ecwmin > 15 || a->ac_ecwmax > 15 ||
            a->ac_ecwmin > a->ac_ecwmax || !a->ac_aifsn ||
            a->ac_aifsn > 15 || a->ac_acm > 1)
            return EINVAL;
        /* The nested tag deliberately matches Linux's WMI command tag. */
        p->tlv_header = FIELD_PREP(WMI_TLV_TAG, WMI_TAG_VDEV_SET_WMM_PARAMS_CMD) |
            FIELD_PREP(WMI_TLV_LEN, sizeof(*p) - TLV_HDR_SIZE);
        p->cwmin = (1U << a->ac_ecwmin) - 1;
        p->cwmax = (1U << a->ac_ecwmax) - 1;
        p->aifs = a->ac_aifsn;
        p->txoplimit = a->ac_txoplimit;
        p->acm = a->ac_acm;
        p->no_ack = 0;
    }
    return 0;
}

/* Called on the state worker before authenticating to a new AP. Do not
 * retain another AP's EDCA values or its four-bit update counter. */
void
qwx_wmm_defaults(struct qwx_softc *sc, struct ieee80211_channel *chan)
{
    struct ieee80211com *ic = &sc->sc_ic;
    enum ieee80211_phymode mode = ic->ic_curmode == IEEE80211_MODE_11B ?
        IEEE80211_MODE_11B : (IEEE80211_IS_CHAN_5GHZ(chan) ?
        IEEE80211_MODE_11A : IEEE80211_MODE_11G);
    memcpy(ic->ic_edca_ac, ieee80211_edca_table[mode], sizeof(ic->ic_edca_ac));
    ic->ic_edca_updtcount = -1;
}

/* State worker only; caller holds spl. WMI may sleep for credits, so never
 * call this from beacon/association-response reception. Stop waits for
 * this worker's reference before deleting the firmware VDEV. */
int
qwx_wmm_apply(struct qwx_softc *sc)
{
    struct qwx_vif *vif = &sc->sc_vif;
    struct wmi_vdev_set_wmm_params_cmd snapshot;
    uint32_t source = sc->sc_ic.ic_edca_updtcount == -1 ? 1 : 2;
    struct mbuf *m;
    int ret;
    if ((sc->sc_flags & (1U << ATH11K_FLAG_CRASH_FLUSH)) ||
        vif->vdev_id >= 32 || !(sc->allocated_vdev_map & (1U << vif->vdev_id)))
        return ESHUTDOWN;
    ret = qwx_wmm_build(&snapshot, vif->vdev_id, sc->sc_ic.ic_edca_ac);
    if (ret) goto failed;
    m = qwx_wmi_alloc_mbuf(sizeof(snapshot));
    if (!m) { ret = ENOMEM; goto failed; }
    memcpy(mtod(m, uint8_t *) + sizeof(struct ath11k_htc_hdr) +
        sizeof(struct wmi_cmd_hdr), &snapshot, sizeof(snapshot));
    ret = qwx_wmi_cmd_send(&sc->wmi.wmi[0], m, WMI_VDEV_SET_WMM_PARAMS_CMDID);
    if (ret) { m_freem(m); goto failed; }
    ++sc->flow_diag.wmm_commands;
    sc->flow_diag.wmm_last_error = 0;
    sc->flow_diag.wmm_source = source;
    for (unsigned i = 0; i < 4; ++i) {
        const struct wmi_wmm_params *p = &snapshot.wmm_params[i];
        sc->flow_diag.wmm_cwmin[i] = p->cwmin;
        sc->flow_diag.wmm_cwmax[i] = p->cwmax;
        sc->flow_diag.wmm_aifs[i] = p->aifs;
        sc->flow_diag.wmm_txop[i] = p->txoplimit;
        sc->flow_diag.wmm_acm[i] = p->acm;
        sc->flow_diag.wmm_no_ack[i] = p->no_ack;
    }
    return 0;
failed:
    ++sc->flow_diag.wmm_failures;
    sc->flow_diag.wmm_last_error = ret;
    return ret;
}

void
qwx_updateedca(struct ieee80211com *ic)
{
    struct qwx_softc *sc = ic->ic_softc;
    ++sc->flow_diag.wmm_updates;
    /* During association the RUN action applies the final negotiated set.
     * During RUN, coalesce changes on the SAME queue as state transitions. */
    if (ic->ic_state == IEEE80211_S_RUN && sc->ns_nstate == IEEE80211_S_RUN &&
        sc->sc_vif.is_up && (ic->ic_if.if_flags & IFF_RUNNING))
        qwx_add_task(sc, sc->sc_nswq, &sc->wmm_task);
}

void
qwx_wmm_task(void *arg)
{
    struct qwx_softc *sc = arg;
    int s = splnet();
    if (!(sc->sc_flags & (1U << ATH11K_FLAG_CRASH_FLUSH)) &&
        sc->sc_ic.ic_state == IEEE80211_S_RUN &&
        sc->ns_nstate == IEEE80211_S_RUN && sc->sc_vif.is_up &&
        (sc->sc_ic.ic_if.if_flags & IFF_RUNNING))
        (void)qwx_wmm_apply(sc);
    refcnt_rele_wake(&sc->task_refs);
    splx(s);
}
