/*
 * Nfa765Wifi adapter: Read-only station, channel and scan snapshots for the macOS clients.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include "internal.h"

/* qwz stores the signal as a signed dBm value in net80211's u_int8_t. */
#define QWZMAC_RSSI_DBM(ni)	((int)(int8_t)(ni)->ni_rssi)

int
qwzmac_qwz_flow_diagnostics(void *p, struct qwzmac_flow_diagnostics *out)
{
    struct qwzmac_dev *qd=p;
    memset(out,0,sizeof(*out));
    if (!qd || !qd->attached || !qd->dev) return ENXIO;
    struct qwx_softc *sc=(struct qwx_softc *)qd->dev;
    struct ieee80211com *ic=&sc->sc_ic;
    struct ifnet *ifp=&ic->ic_if;
    qwzmac_spl_lock();
    *out=sc->flow_diag;
    out->version=QWZMAC_FLOW_DIAG_VERSION; out->size=sizeof(*out);
    out->state=ic->ic_state; out->qfull_mask=sc->qfullmsk;
    out->fifo_len=ifp->if_snd.ifq_len; out->fifo_maxlen=ifp->if_snd.ifq_maxlen;
    out->output_active=ifq_is_oactive(&ifp->if_snd);
    out->fifo_drops=ifp->if_snd.ifq_qdrops;
    out->output_errors=ifp->if_oerrors; out->input_errors=ifp->if_ierrors;
    out->rx_hw_dup_validated=ifp->if_qwzmac_rx_hw_dup_validated;
    out->rx_same_seq_drops=ifp->if_qwzmac_rx_same_seq_drops;
    out->rx_sw_duplicates=ic->ic_stats.is_rx_dup;
    out->tx_ring_size=sc->hw_params.tx_ring_size;
    out->rx_poll_budget=sc->rx_poll_budget;
    qwzmac_dma_diagnostics(out);
    for (unsigned i=0;i<nitems(out->tx_queued) && i<nitems(sc->dp.tx_ring);++i)
        out->tx_queued[i]=sc->dp.tx_ring[i].queued;
    qwzmac_spl_unlock();
    return 0;
}

/* Diagnostic A/B control only. Zero restores the old full-drain policy;
 * nonzero keeps complete MSDUs and the existing safe software repoll. */
int
qwzmac_qwz_set_rx_poll_budget(void *p, unsigned budget)
{
    struct qwzmac_dev *qd=p;
    if (budget > 1024) return EINVAL;
    if (!qd || !qd->attached || !qd->dev) return ENXIO;
    qwzmac_spl_lock();
    ((struct qwx_softc *)qd->dev)->rx_poll_budget=budget;
    qwzmac_spl_unlock();
    return 0;
}

/* Width uses the same validated plan as firmware VDEV/peer commands. */
static unsigned
qwzmac_width(struct ieee80211com *ic, struct ieee80211_node *ni)
{
    struct wmi_channel_arg channel;
    return qwx_phy_channel(ic->ic_softc, ni, &channel);
}

static uint64_t
qwzmac_ni_tx_rate(struct ieee80211com *ic, struct ieee80211_node *ni, int *mcs)
{
    struct qwx_node *nq=(struct qwx_node *)ni;
    (void)ic;
    *mcs=nq->tx_rate_valid && nq->tx_phy>=3 ? (int)nq->tx_mcs : -1;
    return nq->tx_rate_valid ? nq->tx_rate_bps : 0;
}

int
qwzmac_qwz_phy_diagnostics(void *p, struct qwzmac_phy_diagnostics *out)
{
    struct qwzmac_dev *qd=p;
    memset(out,0,sizeof(*out));
    if (!qd || !qd->attached || !qd->dev) return ENXIO;
    struct qwx_softc *sc=(struct qwx_softc *)qd->dev;
    struct ieee80211com *ic=&sc->sc_ic;
    qwzmac_spl_lock();
    *out=sc->phy_diag;
    out->version=QWZMAC_PHY_DIAG_VERSION; out->size=sizeof(*out);
    out->state=ic->ic_state; out->pending_state=sc->ns_nstate;
    out->scan_state=sc->scan.state; out->scan_active=ic->ic_if.if_qwzmac_scan_active;
    out->rx_deauth=ic->ic_stats.is_rx_deauth; out->rx_disassoc=ic->ic_stats.is_rx_disassoc;
    out->active_width=sc->sc_vif.is_up ? sc->sc_vif.started_width : 0;
    out->started_mode=sc->sc_vif.started_phymode;
    out->started_center_mhz=sc->sc_vif.started_center_freq;
    out->local_he_width=ic->ic_he_phy_cap[0]; out->local_vht_caps=ic->ic_vhtcaps;
    out->local_rx80=ic->ic_he_rxmcs_80; out->local_tx80=ic->ic_he_txmcs_80;
    out->local_rx160=ic->ic_he_rxmcs_160; out->local_tx160=ic->ic_he_txmcs_160;
    for (unsigned ch=36;ch<=64;ch+=4) {
        unsigned bit=1U<<((ch-36)/4);
        if (IEEE80211_CHAN_80MHZ_ALLOWED(&ic->ic_channels[ch])) out->allowed80_mask|=bit;
        if (IEEE80211_CHAN_160MHZ_ALLOWED(&ic->ic_channels[ch])) out->allowed160_mask|=bit;
    }
    struct ieee80211_node *ni=ic->ic_bss;
    if (ni && ni->ni_chan && ni->ni_chan!=IEEE80211_CHAN_ANYC) {
        struct wmi_channel_arg channel;
        out->channel=ieee80211_chan2ieee(ic,ni->ni_chan);
        out->planned_width=qwx_phy_channel(sc,ni,&channel);
        out->advertised_width=qwx_phy_channel_advertised(sc,ni,&channel);
        out->ap_he_width=ni->ni_he_phy_cap[0]; out->ap_vht_caps=ni->ni_vhtcaps;
        out->ap_rx80=ni->ni_he_rxmcs_80; out->ap_tx80=ni->ni_he_txmcs_80;
        out->ap_rx160=ni->ni_he_rxmcs_160; out->ap_tx160=ni->ni_he_txmcs_160;
        out->ap_vht_width=ni->ni_vht_raw_valid ? ni->ni_vht_raw_op[0] : ni->ni_vht_chan_width;
        out->ap_vht_center0=ni->ni_vht_raw_valid ? ni->ni_vht_raw_op[1] : ni->ni_vht_chan_center_freq_idx0;
        out->ap_vht_center1=ni->ni_vht_raw_valid ? ni->ni_vht_raw_op[2] : ni->ni_vht_chan_center_freq_idx1;
        struct qwx_node *nq=(struct qwx_node *)ni;
        out->expected_peer=nq->peer_id;
        if (ic->ic_state==IEEE80211_S_RUN && nq->tx_rate_valid) {
            out->rate_bps=nq->tx_rate_bps; out->sample_age_ns=qwzmac_nsecuptime()-nq->tx_rate_time;
            out->tx_phy=nq->tx_phy; out->tx_width=nq->tx_width; out->tx_mcs=nq->tx_mcs;
            out->tx_nss=nq->tx_nss; out->tx_gi_ns=nq->tx_gi_ns; out->tx_ru_tones=nq->tx_ru_tones;
        }
    }
    qwzmac_spl_unlock();
    return 0;
}

/* A real HTT PPDU sample is required; no assumed MCS/GI/stream count. */
uint64_t
qwzmac_qwz_tx_rate(void *p)
{
	struct qwzmac_dev *qd = p;
	struct ieee80211com *ic;
	uint64_t rate = 0;
	int mcs;

	if (qd == NULL || !qd->attached)
		return 0;
	ic = &((struct qwx_softc *)qd->dev)->sc_ic;

	qwzmac_spl_lock();
	if (ic->ic_state == IEEE80211_S_RUN && ic->ic_bss != NULL)
		rate = qwzmac_ni_tx_rate(ic, ic->ic_bss, &mcs);
	qwzmac_spl_unlock();
	return rate;
}

int
qwzmac_qwz_power(void *p)
{
	struct qwzmac_dev *qd = p;
	struct ifnet *ifp;

	if (qd == NULL || !qd->attached)
		return 0;
	ifp = &((struct qwx_softc *)qd->dev)->sc_ic.ic_if;
	return (ifp->if_flags & (IFF_UP | IFF_RUNNING)) ==
	    (IFF_UP | IFF_RUNNING);
}

void
qwzmac_qwz_fw_version(void *p, char *buf, size_t len)
{
	struct qwzmac_dev *qd = p;
	const char *id, *eq;

	if (len == 0)
		return;
	buf[0] = '\0';
	if (qd == NULL || !qd->attached)
		return;
	id = ((struct qwx_softc *)qd->dev)->qmi_target.fw_build_id;
	/* The firmware reports "QC_IMAGE_VERSION_STRING=WLAN.HMT...". */
	for (eq = id; *eq != '\0'; eq++)
		if (*eq == '=') {
			id = eq + 1;
			break;
		}
	strlcpy(buf, id, len);
}


int
qwzmac_qwz_sta_info(void *p, struct qwzmac_sta_info *si)
{
	struct qwzmac_dev *qd = p;
	struct ieee80211com *ic;
	struct ieee80211_node *ni;
	int error = 0;

	memset(si, 0, sizeof(*si));
	si->mcs = -1;
	if (qd == NULL || !qd->attached)
		return ENXIO;
	ic = &((struct qwx_softc *)qd->dev)->sc_ic;

	qwzmac_spl_lock();
	si->state = ic->ic_state;
	ni = ic->ic_bss;
	if (ic->ic_state != IEEE80211_S_RUN || ni == NULL ||
	    ni->ni_chan == NULL) {
		error = ENOTCONN;
	} else {
		/* The negotiated flags, not ic_curmode: net80211 drops that to
		 * 11ac/11n after a background scan. */
		si->phy = (ni->ni_flags & IEEE80211_NODE_HE) ? 5 :
		    (ni->ni_flags & IEEE80211_NODE_VHT) ? 4 :
		    (ni->ni_flags & IEEE80211_NODE_HT) ? 3 :
		    ic->ic_curmode > IEEE80211_MODE_AUTO ? ic->ic_curmode - 1 : 0;
		si->ssid_len = MIN(ni->ni_esslen, sizeof(si->ssid));
		memcpy(si->ssid, ni->ni_essid, si->ssid_len);
		memcpy(si->bssid, ni->ni_bssid, sizeof(si->bssid));
		si->channel = ieee80211_chan2ieee(ic, ni->ni_chan);
		si->width_mhz = qwzmac_width(ic, ni);
		si->rssi_dbm = QWZMAC_RSSI_DBM(ni);
		si->noise_dbm = ATH11K_DEFAULT_NOISE_FLOOR;
		si->rate_bps = qwzmac_ni_tx_rate(ic, ni, &si->mcs);
        struct qwx_node *nq=(struct qwx_node *)ni;
        if (nq->tx_rate_valid) {
            si->nss=nq->tx_nss;
            si->gi_ns=nq->tx_gi_ns;
            si->tx_width_mhz=nq->tx_width;
            si->tx_phy=nq->tx_phy;
        }
	}
	qwzmac_spl_unlock();
	return error;
}

int
qwzmac_qwz_scan_results(void *p, struct qwzmac_bss *out, int max)
{
	struct qwzmac_dev *qd = p;
	struct ieee80211com *ic;
	struct ieee80211_node *ni;
	struct qwzmac_bss *b;
	int n = 0;

	if (qd == NULL || !qd->attached)
		return 0;
	ic = &((struct qwx_softc *)qd->dev)->sc_ic;

	qwzmac_spl_lock();
	RBT_FOREACH(ni, ieee80211_tree, &ic->ic_tree) {
		if (n >= max)
			break;
		if (ni->ni_esslen == 0 || ni->ni_essid[0] == '\0' ||
		    ni->ni_chan == NULL)
			continue;	/* hidden: cannot be picked from a list */
		b = &out[n++];
		memset(b, 0, sizeof(*b));
		b->ssid_len = MIN(ni->ni_esslen, sizeof(b->ssid));
		memcpy(b->ssid, ni->ni_essid, b->ssid_len);
		memcpy(b->bssid, ni->ni_bssid, sizeof(b->bssid));
		b->channel = ieee80211_chan2ieee(ic, ni->ni_chan);
		b->rssi_dbm = QWZMAC_RSSI_DBM(ni);
		b->supported_rsnprotos = ni->ni_supported_rsnprotos;
		b->rsnprotos = ni->ni_rsnprotos;
		b->supported_rsnakms = ni->ni_supported_rsnakms;
		b->rsnakms = ni->ni_rsnakms;
		b->rsnciphers = ni->ni_rsnciphers;
		b->rsngroupcipher = ni->ni_rsngroupcipher;
		b->rsngroupmgmtcipher = ni->ni_rsngroupmgmtcipher;
		b->rsncipher = ni->ni_rsncipher;
		b->capinfo = ni->ni_capinfo;
		b->rsncaps = ni->ni_rsncaps;
	}
	qwzmac_spl_unlock();
	return n;
}

int
qwzmac_qwz_channels(void *p, struct qwzmac_chan *out, int max)
{
	struct qwzmac_dev *qd = p;
	struct ieee80211com *ic;
	struct ieee80211_channel *c;
	struct qwzmac_chan *o;
	int i, n = 0;

	if (qd == NULL || !qd->attached)
		return 0;
	ic = &((struct qwx_softc *)qd->dev)->sc_ic;

	qwzmac_spl_lock();
	for (i = 1; i <= IEEE80211_CHAN_MAX && n < max; i++) {
		c = &ic->ic_channels[i];
		/*
		 * Every channel the regulatory data allows, not net80211's
		 * active set: that one follows the current phy mode, and
		 * once associated to an 802.11ac AP (mode 11ac) it keeps only
		 * the 5 GHz VHT channels, which dropped the 2.4 GHz networks
		 * from the macOS Wi-Fi list.
		 */
		if (c->ic_flags == 0)
			continue;
		o = &out[n++];
		o->channel = i;
		o->freq_mhz = c->ic_freq;
		o->flags = 0;
		if (IEEE80211_IS_CHAN_2GHZ(c))
			o->flags |= QWZMAC_CHAN_2GHZ;
		if (IEEE80211_IS_CHAN_5GHZ(c))
			o->flags |= QWZMAC_CHAN_5GHZ;
		if (c->ic_flags & IEEE80211_CHAN_PASSIVE)
			o->flags |= QWZMAC_CHAN_PASSIVE;
		if (IEEE80211_CHAN_40MHZ_ALLOWED(c))
			o->flags |= QWZMAC_CHAN_40MHZ;
		if (IEEE80211_CHAN_80MHZ_ALLOWED(c))
			o->flags |= QWZMAC_CHAN_80MHZ;
		if (IEEE80211_CHAN_HE(c))
			o->flags |= QWZMAC_CHAN_HE;
	}
    struct qwx_softc *sc=(struct qwx_softc *)qd->dev;
    for (unsigned i=0;i<sc->sixghz.count && n<max;++i) {
        const struct qwzmac_6_channel *six=&sc->sixghz.channels[i];
        o=&out[n++];o->channel=six->number;o->freq_mhz=six->freq;
        o->flags=QWZMAC_CHAN_6GHZ|QWZMAC_CHAN_HE|QWZMAC_CHAN_PASSIVE;
    }
	qwzmac_spl_unlock();
	return n;
}


int
qwzmac_qwz_country(void *p, char cc[3])
{
	struct qwzmac_dev *qd = p;
	struct qwx_softc *sc;
	int error = 0;

	cc[0] = cc[1] = cc[2] = '\0';
	if (qd == NULL || !qd->attached)
		return ENXIO;
	sc = (struct qwx_softc *)qd->dev;
	qwzmac_spl_lock();
	if (sc->new_alpha2[0] == '\0')
		error = ENXIO;
	else
		memcpy(cc, sc->new_alpha2, 2);
	qwzmac_spl_unlock();
	return error;
}

int
qwzmac_qwz_scan_poll(void *p, uint32_t ticket)
{
	struct qwzmac_dev *qd = p;
	struct ifnet *ifp;
	int error;
	if (qwzmac_mgmt_busy(qd)) return EBUSY;
	qwzmac_spl_lock();
	ifp = &((struct qwx_softc *)qd->dev)->sc_ic.ic_if;
	if (!(ifp->if_flags & IFF_RUNNING)) error = ENETDOWN;
	else if (ticket != ifp->if_qwzmac_scan_done) error = EINPROGRESS;
	else error = ifp->if_qwzmac_scan_done_error;
	qwzmac_spl_unlock();
	return error;
}

/* HT capabilities and operation, VHT capabilities and HE capabilities of a node, as elements. */
static void
qwzmac_add_phy_ies(struct ieee80211_node *ni, unsigned channel, uint8_t **iep,
    uint8_t *end)
{
	uint8_t *ie = *iep;
	uint8_t phy0 = ni->ni_he_phy_cap[0];
	unsigned hemcs = IEEE80211_HE_MCS_NSS_SIZE(phy0);

	if ((ni->ni_flags & IEEE80211_NODE_HTCAP) && end - ie >= 2 + 26) {
		*ie++ = IEEE80211_ELEMID_HTCAPS; *ie++ = 26;
		*ie++ = ni->ni_htcaps; *ie++ = ni->ni_htcaps >> 8;
		*ie++ = ni->ni_ampdu_param;
		/* The supported MCS set: the Rx bitmap, the highest Rx rate, the Tx set. */
		memcpy(ie, ni->ni_rxmcs, sizeof(ni->ni_rxmcs)); ie += sizeof(ni->ni_rxmcs);
		*ie++ = ni->ni_max_rxrate; *ie++ = ni->ni_max_rxrate >> 8;
		*ie++ = ni->ni_tx_mcs_set;
		*ie++ = 0; *ie++ = 0; *ie++ = 0;
		*ie++ = ni->ni_htxcaps; *ie++ = ni->ni_htxcaps >> 8;
		*ie++ = ni->ni_txbfcaps; *ie++ = ni->ni_txbfcaps >> 8;
		*ie++ = ni->ni_txbfcaps >> 16; *ie++ = ni->ni_txbfcaps >> 24;
		*ie++ = ni->ni_aselcaps;
	}
	if ((ni->ni_flags & IEEE80211_NODE_HTCAP) && end - ie >= 2 + 22) {
		*ie++ = IEEE80211_ELEMID_HTOP; *ie++ = 22;
		/* net80211 records the primary channel only from a parsed HT
		 * operation element; the channel the BSS was heard on is it. */
		*ie++ = ni->ni_primary_chan ? ni->ni_primary_chan : channel;
		*ie++ = ni->ni_htop0;
		*ie++ = ni->ni_htop1 & 0xff; *ie++ = ni->ni_htop1 >> 8;
		*ie++ = ni->ni_htop2 & 0xff; *ie++ = ni->ni_htop2 >> 8;
		memcpy(ie, ni->ni_basic_mcs, 16); ie += 16;
	}
	if ((ni->ni_flags & IEEE80211_NODE_VHTCAP) && end - ie >= 2 + 12) {
		*ie++ = IEEE80211_ELEMID_VHTCAPS; *ie++ = 12;
		*ie++ = ni->ni_vhtcaps; *ie++ = ni->ni_vhtcaps >> 8;
		*ie++ = ni->ni_vhtcaps >> 16; *ie++ = ni->ni_vhtcaps >> 24;
		*ie++ = ni->ni_vht_rxmcs; *ie++ = ni->ni_vht_rxmcs >> 8;
		*ie++ = ni->ni_vht_rx_max_lgi_mbit_s;
		*ie++ = ni->ni_vht_rx_max_lgi_mbit_s >> 8;
		*ie++ = ni->ni_vht_txmcs; *ie++ = ni->ni_vht_txmcs >> 8;
		*ie++ = ni->ni_vht_tx_max_lgi_mbit_s;
		*ie++ = ni->ni_vht_tx_max_lgi_mbit_s >> 8;
	}
	if ((ni->ni_flags & IEEE80211_NODE_HECAP) &&
	    end - ie >= 3 + IEEE80211_HE_CAPS_FIXED_LEN + hemcs + ni->ni_he_ppe_len) {
		*ie++ = IEEE80211_ELEMID_EXTENSION;
		*ie++ = 1 + IEEE80211_HE_CAPS_FIXED_LEN + hemcs + ni->ni_he_ppe_len;
		*ie++ = IEEE80211_ELEMID_EXT_HECAPS;
		memcpy(ie, ni->ni_he_mac_cap, IEEE80211_HE_MAC_CAPS_LEN);
		ie += IEEE80211_HE_MAC_CAPS_LEN;
		memcpy(ie, ni->ni_he_phy_cap, IEEE80211_HE_PHY_CAPS_LEN);
		ie += IEEE80211_HE_PHY_CAPS_LEN;
		*ie++ = ni->ni_he_rxmcs_80; *ie++ = ni->ni_he_rxmcs_80 >> 8;
		*ie++ = ni->ni_he_txmcs_80; *ie++ = ni->ni_he_txmcs_80 >> 8;
		if (phy0 & IEEE80211_HE_PHYCAP0_CHAN_WIDTH_160_IN_5G) {
			*ie++ = ni->ni_he_rxmcs_160; *ie++ = ni->ni_he_rxmcs_160 >> 8;
			*ie++ = ni->ni_he_txmcs_160; *ie++ = ni->ni_he_txmcs_160 >> 8;
		}
		if (phy0 & IEEE80211_HE_PHYCAP0_CHAN_WIDTH_8080_IN_5G) {
			*ie++ = ni->ni_he_rxmcs_80p80; *ie++ = ni->ni_he_rxmcs_80p80 >> 8;
			*ie++ = ni->ni_he_txmcs_80p80; *ie++ = ni->ni_he_txmcs_80p80 >> 8;
		}
    memcpy(ie, ni->ni_he_ppe, ni->ni_he_ppe_len); ie += ni->ni_he_ppe_len;
    }
    /* Native clients need the operation IEs as well as the capability IEs. */
    if ((ni->ni_flags & IEEE80211_NODE_VHTCAP) && end-ie >= 7) {
        *ie++=IEEE80211_ELEMID_VHTOP; *ie++=5;
        *ie++=ni->ni_vht_raw_valid ? ni->ni_vht_raw_op[0] : ni->ni_vht_chan_width;
        *ie++=ni->ni_vht_raw_valid ? ni->ni_vht_raw_op[1] : ni->ni_vht_chan_center_freq_idx0;
        *ie++=ni->ni_vht_raw_valid ? ni->ni_vht_raw_op[2] : ni->ni_vht_chan_center_freq_idx1;
        *ie++=ni->ni_vht_basic_mcs; *ie++=ni->ni_vht_basic_mcs>>8;
    }
    if ((ni->ni_flags & IEEE80211_NODE_HECAP) && end-ie >= 9) {
        *ie++=IEEE80211_ELEMID_EXTENSION; *ie++=7; *ie++=IEEE80211_ELEMID_EXT_HEOP;
        /* Optional VHT/co-hosted/6GHz payloads are not in this fixed IE. */
        *ie++=ni->ni_he_oper_params[0];
        *ie++=ni->ni_he_oper_params[1]&~0xc0;
        *ie++=ni->ni_he_oper_params[2]&~0x02;
        *ie++=ni->ni_he_oper_params[3];
        *ie++=ni->ni_he_basic_mcs; *ie++=ni->ni_he_basic_mcs>>8;
    }

	*iep = ie;
}

static void
qwzmac_copy_bss(struct ieee80211com *ic, struct ieee80211_node *ni,
    struct qwzmac_scan_bss *b)
{
	unsigned channel = ieee80211_chan2ieee(ic, ni->ni_chan), rates;
	uint8_t *ie;
    if (ni->ni_chan && IEEE80211_IS_CHAN_6GHZ(ni->ni_chan)) {
        struct qwx_softc *sc=ic->ic_softc;
        *b=sc->six_join_bss;b->rssi_dbm=QWZMAC_RSSI_DBM(ni);return;
    }
	memset(b, 0, sizeof(*b));
	b->ssid_len = ni->ni_esslen;
	memcpy(b->ssid, ni->ni_essid, b->ssid_len);
	memcpy(b->bssid, ni->ni_bssid, 6);
	b->channel = channel;
	b->interval = ni->ni_intval;
	b->capability = ni->ni_capinfo;
	b->rssi_dbm = QWZMAC_RSSI_DBM(ni);
	ie = b->ies;
	*ie++ = 0; *ie++ = b->ssid_len;
	memcpy(ie, b->ssid, b->ssid_len); ie += b->ssid_len;
	rates = MIN(ni->ni_rates.rs_nrates, 8);
	*ie++ = 1; *ie++ = rates;
	memcpy(ie, ni->ni_rates.rs_rates, rates); ie += rates;
	*ie++ = 3; *ie++ = 1; *ie++ = channel;
	/* Preserve RSN/WPA bytes; do not reinterpret security capabilities. */
	if (ni->ni_rsnie != NULL) {
		size_t len = (size_t)ni->ni_rsnie[1] + 2;
		memcpy(ie, ni->ni_rsnie, len); ie += len;
	}
	/*
	 * macOS tells 11n, 11ac and 11ax networks apart by looking for these
	 * elements in the scan result (the HT operation, the VHT capabilities, the
	 * HE capabilities; nothing else is checked, but the contents are used
	 * too). Without them every 5 GHz network is "802.11a". net80211 keeps the
	 * fields, not the elements, so build them. They come after RSN, and only
	 * if they fit: the RSN element must not be cut.
	 */
	qwzmac_add_phy_ies(ni, channel, &ie, b->ies + sizeof(b->ies));
	b->ie_len = ie - b->ies; /* <= 34+10+3+257+24+14+29 */
}

static int
qwzmac_scan_copy(void *p, uint32_t ticket, struct qwzmac_scan_bss *out, int max, int progress)
{
	struct qwzmac_dev *qd = p;
	struct ieee80211com *ic;
	struct ieee80211_node *ni;
	int n = 0;
	if (out == NULL || max <= 0 || qwzmac_mgmt_busy(qd))
		return 0;
	qwzmac_spl_lock();
	ic = &((struct qwx_softc *)qd->dev)->sc_ic;
	/* Live results follow the reference fronts' per-RX ScanResult path.
	 * The final snapshot still requires successful firmware completion. */
	if (!qwzmac_scan_publishable(ticket, ic->ic_if.if_qwzmac_scan_active,
	    ic->ic_if.if_qwzmac_scan_done, ic->ic_if.if_qwzmac_scan_done_error, progress)) {
		qwzmac_spl_unlock();
		return 0;
	}
    struct qwx_softc *sc=(struct qwx_softc *)qd->dev;
    unsigned six=sc->sixghz.ticket==ticket ? sc->sixghz.bss_count : 0;
    int legacy_limit=max-(int)MIN(six,(unsigned)max/2);
	RBT_FOREACH(ni, ieee80211_tree, &ic->ic_tree) {
		struct qwzmac_scan_bss *b;
		unsigned channel;
		if (n >= legacy_limit) break;
		/* Cache membership is not proof that the AP was heard this scan. */
		if (!qwzmac_scan_observed(&ni->ni_qwzmac_scan_seen, ticket)) continue;
		if (ni->ni_chan == NULL || ni->ni_chan == IEEE80211_CHAN_ANYC ||
		    ni->ni_esslen > 32) continue;
		channel = ieee80211_chan2ieee(ic, ni->ni_chan);
		if (channel == 0 || channel > 196) continue;
		b = &out[n++];
		qwzmac_copy_bss(ic, ni, b);
	}
    if (sc->sixghz.ticket==ticket)
        for (unsigned i=0;i<sc->sixghz.bss_count && n<max;++i) out[n++]=sc->sixghz.bss[i];
	qwzmac_spl_unlock();
	return n;
}

int
qwzmac_qwz_scan_snapshot(void *p, uint32_t ticket, struct qwzmac_scan_bss *out, int max)
{
	return qwzmac_scan_copy(p, ticket, out, max, 0);
}

int
qwzmac_qwz_scan_progress(void *p, uint32_t ticket, struct qwzmac_scan_bss *out, int max)
{
	return qwzmac_scan_copy(p, ticket, out, max, 1);
}

int
qwzmac_qwz_native_status(void *p, struct qwzmac_native_status *status)
{
	struct qwzmac_dev *qd = p;
	struct ieee80211com *ic;
	struct ifnet *ifp;
	memset(status, 0, sizeof(*status));
	if (qwzmac_mgmt_busy(qd)) return EBUSY;
	qwzmac_spl_lock();
	ic = &((struct qwx_softc *)qd->dev)->sc_ic;
	ifp = &ic->ic_if;
	qwzmac_qwz_sta_info(p, &status->station); /* recursive spl lock */
	if (ic->ic_state == IEEE80211_S_RUN && ic->ic_bss && ic->ic_bss->ni_chan &&
	    ic->ic_bss->ni_chan != IEEE80211_CHAN_ANYC) {
		qwzmac_copy_bss(ic, ic->ic_bss, &status->bss);
		struct ieee80211_node *ni = ic->ic_bss;
		/* Current-channel metadata for airportd's post-join link event.
		 * This OpenBSD has no separate CHAN_DFS/HT40U flags: use the same
		 * dfs_set rule as qwz's WMI channel list, and the negotiated HT op. */
		if (IEEE80211_IS_CHAN_2GHZ(ni->ni_chan)) status->channel_flags |= QWZMAC_CHAN_2GHZ;
		if (IEEE80211_IS_CHAN_5GHZ(ni->ni_chan)) status->channel_flags |= QWZMAC_CHAN_5GHZ;
        if (IEEE80211_IS_CHAN_6GHZ(ni->ni_chan))
            status->channel_flags|=QWZMAC_CHAN_6GHZ|QWZMAC_CHAN_HE;
		if (ni->ni_chan->ic_flags & IEEE80211_CHAN_PASSIVE) status->channel_flags |= QWZMAC_CHAN_PASSIVE;
		if (IEEE80211_IS_CHAN_5GHZ(ni->ni_chan) &&
		    (ni->ni_chan->ic_flags & IEEE80211_CHAN_PASSIVE)) status->channel_flags |= QWZMAC_CHAN_DFS;
		if ((ni->ni_htop0 & IEEE80211_HTOP0_SCO_MASK) == IEEE80211_HTOP0_SCO_SCA)
			status->channel_flags |= QWZMAC_CHAN_EXT_ABOVE;
		status->rate_count = MIN(ni->ni_rates.rs_nrates, sizeof(status->rates));
		memcpy(status->rates, ni->ni_rates.rs_rates, status->rate_count);
		if (ni->ni_flags & IEEE80211_NODE_HT)
			memcpy(status->ht_mcs, ni->ni_rxmcs, sizeof(status->ht_mcs));
		status->vht_mcs = (ni->ni_flags & IEEE80211_NODE_VHT) ? ni->ni_vht_txmcs : 0xffff;
		status->he_mcs = 0xffff;
		if (ni->ni_flags & IEEE80211_NODE_HE) {
			uint16_t local = ic->ic_he_rxmcs_80, peer = ni->ni_he_txmcs_80;
			for (unsigned n = 0; n < 8; ++n) {
				unsigned a = (local >> (2*n)) & 3, b = (peer >> (2*n)) & 3;
				unsigned common = a == 3 || b == 3 ? 3 : MIN(a,b);
				status->he_mcs = (status->he_mcs & ~(3U << (2*n))) | (common << (2*n));
			}
		}
		if (ic->ic_flags & IEEE80211_F_RSNON) {
			uint8_t *end = ieee80211_add_rsn(status->negotiated_rsn, ic, ni);
			status->negotiated_rsn_length = end - status->negotiated_rsn;
		}
		status->authorized = ifp->if_link_state >= LINK_STATE_UP &&
		    (!(ic->ic_flags & IEEE80211_F_RSNON) || ic->ic_bss->ni_port_valid);
		status->beacon_sequence = ifp->if_qwzmac_beacon_sequence;
		status->beacon_length = ifp->if_qwzmac_beacon_length;
		memcpy(status->beacon, ifp->if_qwzmac_beacon, status->beacon_length);
	}
	qwzmac_spl_unlock();
	return 0;
}

int
qwzmac_qwz_6_diagnostics(void *p, struct qwzmac_6_diagnostics *out)
{
    struct qwzmac_dev *qd=p;
    if (!qd || !qd->attached || !out) return ENXIO;
    qwzmac_spl_lock();
    struct qwzmac_6_state *six=&((struct qwx_softc *)qd->dev)->sixghz;
    memset(out,0,sizeof(*out));out->version=2;out->size=sizeof(*out);
    out->channel_count=six->count;out->bss_count=six->bss_count;out->ticket=six->ticket;
    out->passive_only=1;out->join_supported=qd->ops.auth_ready && six->tx_rule_count;
    out->reg_events=six->reg_events;out->reg_errors=six->reg_errors;
    out->scan_requests=six->scan_requests;out->rx_seen=six->rx_seen;out->rx_rejected=six->rx_rejected;
    out->reg=six->reg;
    qwzmac_spl_unlock();return 0;
}

int qwzmac_6_scan_enabled=1;
char qwzmac_country_name[3];
