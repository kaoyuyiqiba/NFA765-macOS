/* Explicit HE-only SAE station join and radio transport. GPL-2.0-only.
 * Mirrors ath11k's separate auth/vdev/peer steps; never sends Open auth. */
#include "internal.h"
#include <qwzmac/sixghz_join.h>

static int auth_peer_ready(struct qwx_softc *sc, unsigned frequency,
    const uint8_t peer[6])
{
    struct ieee80211com *ic=&sc->sc_ic;
    struct ieee80211_node *ni=ic->ic_bss;
    if (!(ic->ic_if.if_flags&IFF_RUNNING) || ic->ic_state!=IEEE80211_S_AUTH ||
        sc->scan.state!=ATH11K_SCAN_IDLE || !sc->num_started_vdevs ||
        !ni || !ni->ni_chan || ni->ni_chan==IEEE80211_CHAN_ANYC ||
        !IEEE80211_IS_CHAN_6GHZ(ni->ni_chan) || ni->ni_chan->ic_freq!=frequency ||
        ni->ni_rsnakms!=IEEE80211_AKM_SAE || !ni->ni_he_6ghz_op_valid ||
        !IEEE80211_ADDR_EQ(ni->ni_bssid,peer)) return 0;
    if (!sc->sc_vif.started_width ||
        !qwzmac_6_tx_allowed(&sc->sixghz,frequency,sc->sc_vif.started_center_freq,
            sc->sc_vif.started_width,(ni->ni_he_6ghz_op[1]>>3)&7)) return 0;
    return qwx_peer_find_by_id(sc,sc->bss_peer_id)!=NULL;
}

int qwzmac_qwz_auth_bind(void *p, uint64_t generation, const uint8_t own[6],
    const uint8_t peer[6], unsigned frequency)
{
    struct qwzmac_dev *qd=p;
    if (!generation || !own || !peer || qwzmac_mgmt_busy(qd)) return EINVAL;
    struct qwx_softc *sc=(struct qwx_softc *)qd->dev;
    struct ifnet *ifp=&sc->sc_ic.ic_if;
    qwzmac_spl_lock();
    int error=0;
    if (!auth_peer_ready(sc,frequency,peer) ||
        memcmp(own,sc->sc_ic.ic_myaddr,6)) error=ENETDOWN;
    else if (ifp->if_qwzmac_auth_generation &&
        ifp->if_qwzmac_auth_generation!=generation) error=EBUSY;
    else {
        ifp->if_qwzmac_auth_generation=generation;
        ifp->if_qwzmac_auth_frequency=frequency;
        memcpy(ifp->if_qwzmac_auth_peer,peer,6);
    }
    qwzmac_spl_unlock();return error;
}
void qwzmac_qwz_auth_unbind(void *p, uint64_t generation)
{
    struct qwzmac_dev *qd=p;
    if (!qd || !qd->attached || !generation) return;
    qwzmac_spl_lock();
    struct ifnet *ifp=&((struct qwx_softc *)qd->dev)->sc_ic.ic_if;
    if (ifp->if_qwzmac_auth_generation==generation) {
        ifp->if_qwzmac_auth_generation=0;ifp->if_qwzmac_auth_frequency=0;
        memset(ifp->if_qwzmac_auth_peer,0,6);
    }
    qwzmac_spl_unlock();
}
int qwzmac_qwz_auth_tx(void *p, uint64_t generation, uint32_t ticket,
    unsigned frequency, const uint8_t *frame, size_t length)
{
    struct qwzmac_dev *qd=p;
    if (!generation || !ticket || !frame || length<30 || length>536 ||
        frame[0]!=IEEE80211_FC0_SUBTYPE_AUTH || (frame[1]&0xc7) ||
        (frame[22]&15) || frame[24]!=3 || frame[25]!=0 ||
        qwzmac_mgmt_busy(qd)) return EINVAL;
    struct qwx_softc *sc=(struct qwx_softc *)qd->dev;
    struct ieee80211com *ic=&sc->sc_ic;
    struct ifnet *ifp=&ic->ic_if;
    int error=ENETDOWN;
    qwzmac_spl_lock();
    if (ifp->if_qwzmac_auth_generation!=generation ||
        ifp->if_qwzmac_auth_frequency!=frequency ||
        !auth_peer_ready(sc,frequency,ifp->if_qwzmac_auth_peer) ||
        memcmp(frame+4,ifp->if_qwzmac_auth_peer,6) ||
        memcmp(frame+10,ic->ic_myaddr,6) || memcmp(frame+16,frame+4,6)) goto out;
    struct mbuf *m=m_gethdr(M_DONTWAIT,MT_DATA);
    if (!m) {error=ENOBUFS;goto out;}
    if (length>MHLEN) MCLGET(m,M_DONTWAIT);
    if (length>MHLEN && !(m->m_flags&M_EXT)) {m_freem(m);error=ENOBUFS;goto out;}
    memcpy(mtod(m,void *),frame,length);m->m_len=m->m_pkthdr.len=length;
    struct ieee80211_node *ni=ic->ic_bss;
    /* Share the normal management sequence allocator with ASSOC/PMF. */
    struct ieee80211_frame *wh=mtod(m,struct ieee80211_frame *);
    *(uint16_t *)wh->i_seq=htole16(ni->ni_txseq<<IEEE80211_SEQ_SEQ_SHIFT);
    ni->ni_txseq=(ni->ni_txseq+1)&0xfff;
    ieee80211_ref_node(ni);
    error=qwx_auth_mgmt_tx(sc,ni,m,generation,ticket);
    if (error) ieee80211_release_node(ic,ni);
out:
    qwzmac_spl_unlock();return error;
}

/* The SAE path bypasses ieee80211_auth_open(), including its RSN reset.
 * The BSS node is reused: node_cleanup() frees IEs/timers but deliberately
 * leaves replay counters and key state intact. Reset only after the old FW
 * peer has been removed, never on retransmitted M1 or an in-place rekey.
 * Linux wpa_supplicant wpa_sm_notify_assoc() clears replay state and PTK at
 * this same new-association boundary. PMKSA cache entries remain separate. */
static int
qwx_6_reset_session(struct ieee80211com *ic)
{
    struct ieee80211_node *ni=ic->ic_bss;
    if (!ni || ic->ic_opmode!=IEEE80211_M_STA || ic->ic_state!=IEEE80211_S_SCAN)
        return EBUSY;
    /* The first SAE association bypasses setup_node/node_copy. Bind the
     * owner before installing callbacks that dereference ni_ic. */
    ni->ni_ic=ic;
    printf("Nfa765Wifi: SAE new session reset old_replay_valid=%u old_cipher=%u old_port=%u owner_ready=%u\n",
        ni->ni_replaycnt_ok,ni->ni_pairwise_key.k_cipher,ni->ni_port_valid,ni->ni_ic==ic);
    ni->ni_flags&=~(IEEE80211_NODE_TXRXPROT|IEEE80211_NODE_RXMGMTPROT|
        IEEE80211_NODE_TXMGMTPROT|IEEE80211_NODE_PMK|IEEE80211_NODE_PMKID|
        IEEE80211_NODE_RSN_NEW_PTK|IEEE80211_NODE_REKEY);
    ni->ni_port_valid=0;
    /* qwx_delete_key() will not queue deletion against a newly created peer
     * in SCAN; software BIP/CCMP state is released by the existing callbacks. */
    if (ni->ni_pairwise_key.k_cipher!=IEEE80211_CIPHER_NONE)
        (*ic->ic_delete_key)(ic,ni,&ni->ni_pairwise_key);
    explicit_bzero(&ni->ni_pairwise_key,sizeof(ni->ni_pairwise_key));
    ieee80211_crypto_clear_groupkeys(ic);
    explicit_bzero(&ni->ni_ptk,sizeof(ni->ni_ptk));
    explicit_bzero(ni->ni_pmk,sizeof(ni->ni_pmk));
    explicit_bzero(ni->ni_pmkid,sizeof(ni->ni_pmkid));
    explicit_bzero(ni->ni_nonce,sizeof(ni->ni_nonce));
    ni->ni_replaycnt=ni->ni_reqreplaycnt=0;
    ni->ni_replaycnt_ok=ni->ni_reqreplaycnt_ok=0;
    ni->ni_rsn_supp_state=RSNA_SUPP_INITIALIZE;
    ni->ni_rsn_retries=ni->ni_key_count=0;
    ni->ni_associd=ni->ni_assoc_fail=0;
    ni->ni_rxseq=0xffffU;
    for (unsigned tid=0;tid<IEEE80211_NUM_TID;++tid)
        ni->ni_qos_rxseqs[tid]=0xffffU;
    ieee80211_node_set_timeouts(ni);
    return 0;
}

/* Called by qwx state task AFTER tearing down the previous peer. The caller
 * owns spl. An accepted request carries a copied candidate, never credentials. */
int qwx_6_join_start(struct qwx_softc *sc)
{
    struct ieee80211com *ic=&sc->sc_ic;
    struct ieee80211_node *ni=ic->ic_bss;
    struct qwzmac_scan_bss *b=&sc->six_join_bss;
    struct qwzmac_6_profile p;
    sc->six_join_pending=0;
    uint64_t now=qwzmac_nsecuptime()/1000000U;
    if (!qwzmac_6_join_candidate(&sc->sixghz,b->freq_mhz,b->bssid,
        b->ssid,b->ssid_len,now) || !qwzmac_6_profile(b,&p) ||
        !qwzmac_6_tx_allowed(&sc->sixghz,b->freq_mhz,b->freq_mhz,20,p.ap_type) ||
        !(ic->ic_caps&IEEE80211_C_MFP) || !(ic->ic_flags&IEEE80211_F_HEON)) return EACCES;
    int reset_error=qwx_6_reset_session(ic);
    if (reset_error) return reset_error;
    struct ieee80211_channel *c=&ic->ic_channels6[b->channel];
    memset(c,0,sizeof(*c));c->ic_freq=b->freq_mhz;c->ic_flags=IEEE80211_CHAN_OFDM;
    c->ic_xflags=IEEE80211_CHANX_6GHZ|IEEE80211_CHANX_HE;
    ni->ni_chan=c;
    memcpy(ni->ni_macaddr,b->bssid,6);memcpy(ni->ni_bssid,b->bssid,6);
    memset(ni->ni_essid,0,sizeof(ni->ni_essid));
    memcpy(ni->ni_essid,b->ssid,b->ssid_len);ni->ni_esslen=b->ssid_len;
    ni->ni_intval=b->interval;ni->ni_capinfo=b->capability;ni->ni_rssi=b->rssi_dbm;
    ni->ni_state=IEEE80211_STA_BSS;
    ni->ni_rsnprotos=ni->ni_supported_rsnprotos=IEEE80211_PROTO_RSN;
    ni->ni_rsnakms=ni->ni_supported_rsnakms=IEEE80211_AKM_SAE;
    ni->ni_rsnciphers=ni->ni_rsncipher=ni->ni_rsngroupcipher=IEEE80211_CIPHER_CCMP;
    ni->ni_rsngroupmgmtcipher=IEEE80211_CIPHER_BIP;
    ni->ni_rsncaps=IEEE80211_RSNCAP_MFPC|IEEE80211_RSNCAP_MFPR;
    ni->ni_flags=IEEE80211_NODE_QOS|IEEE80211_NODE_MFP;
    ni->ni_port_valid=0;
    /* Same eight OFDM rates as Linux's 6 GHz band; advertised in AssocReq. */
    ni->ni_rates=ic->ic_sup_rates[IEEE80211_MODE_11A];ni->ni_txrate=0;
    if (ieee80211_save_ie(p.rsn,&ni->ni_rsnie)) return ENOMEM;
    ieee80211_setup_hecaps(ni,p.hecap+3,p.hecap[1]-1);
    ni->ni_he_6ghz_capa=p.cap6;ni->ni_he_6ghz_rx_width=0;
    if (!ieee80211_setup_heop(ni,p.heop+3,p.heop[1]-1,1) ||
        !ieee80211_node_supports_he(ni)) return EINVAL;
    explicit_bzero(ic->ic_psk,sizeof(ic->ic_psk));
    ic->ic_rsnprotos=IEEE80211_PROTO_RSN;ic->ic_rsnakms=IEEE80211_AKM_SAE;
    ic->ic_rsnciphers=ic->ic_rsngroupcipher=IEEE80211_CIPHER_CCMP;
    ic->ic_rsngroupmgmtcipher=IEEE80211_CIPHER_BIP;
    ic->ic_flags|=IEEE80211_F_RSNON|IEEE80211_F_MFPR;
    ic->ic_flags&=~(IEEE80211_F_WEPON|IEEE80211_F_PSK);
    memcpy(ic->ic_des_bssid,b->bssid,6);ic->ic_flags|=IEEE80211_F_DESBSSID;
    ieee80211_he_negotiate(ic,ni);
    if (!(ni->ni_flags&IEEE80211_NODE_HE)) return EINVAL;
    ieee80211_setmode(ic,IEEE80211_MODE_11AX);
    ieee80211_new_state(ic,IEEE80211_S_AUTH,-1);
    return 0;
}

/* Kernel-only: the broker has verified peer Confirm and all required real TX
 * completions. Bind the PMKSA to exactly this live radio session, then ASSOC. */
int qwzmac_qwz_auth_complete(void *p, uint64_t generation,
    const uint8_t own[6], const uint8_t peer[6], unsigned frequency,
    const uint8_t pmk[32], const uint8_t pmkid[16])
{
    struct qwzmac_dev *qd=p;
    if (!generation || !own || !peer || !pmk || !pmkid || qwzmac_mgmt_busy(qd)) return EINVAL;
    struct qwx_softc *sc=(struct qwx_softc *)qd->dev;
    struct ieee80211com *ic=&sc->sc_ic;
    struct ifnet *ifp=&ic->ic_if;
    qwzmac_spl_lock();int error=EAGAIN;
    if (ifp->if_qwzmac_auth_generation!=generation ||
        ifp->if_qwzmac_auth_frequency!=frequency || !auth_peer_ready(sc,frequency,peer) ||
        memcmp(own,ic->ic_myaddr,6)) goto out;
    if (!ieee80211_pmksa_add_sae(ic,peer,pmk,pmkid,3600)) {error=ENOMEM;goto out;}
    memcpy(ic->ic_bss->ni_pmkid,pmkid,16);
    ic->ic_bss->ni_flags|=IEEE80211_NODE_PMKID;
    ifp->if_qwzmac_auth_generation=0; ifp->if_qwzmac_auth_frequency=0;
    memset(ifp->if_qwzmac_auth_peer,0,6);
    ieee80211_new_state(ic,IEEE80211_S_ASSOC,-1);error=0;
out:
    qwzmac_spl_unlock();return error;
}
void qwzmac_qwz_auth_abort(void *p, uint64_t generation)
{
    struct qwzmac_dev *qd=p;
    if (!generation || !qd || !qd->attached) return;
    qwzmac_spl_lock();
    struct ieee80211com *ic=&((struct qwx_softc *)qd->dev)->sc_ic;
    if (ic->ic_if.if_qwzmac_auth_generation==generation) {
        ic->ic_if.if_qwzmac_auth_generation=0;
        ic->ic_if.if_qwzmac_auth_frequency=0;
        memset(ic->ic_if.if_qwzmac_auth_peer,0,6);
        if (ic->ic_state==IEEE80211_S_AUTH && ic->ic_bss->ni_rsnakms==IEEE80211_AKM_SAE)
            ieee80211_new_state(ic,IEEE80211_S_SCAN,-1);
    }
    qwzmac_spl_unlock();
}
