/* NFA765 VHT/HE station support. GPL-2.0-only.
 * WMI field semantics follow Linux v6.6 ath11k/mac.c and dp_rx.c.
 * See patches/PHY-SOURCES.md for the pinned reference and limitations.
 */
#include "internal.h"
#include <qwzmac/phy.h>
#include <qwzmac/sixghz_join.h>

static unsigned
qwx_phy_chains(uint32_t mask)
{
    return __builtin_popcount(mask);
}

static unsigned
qwx_phy_nss160(const struct ath11k_pdev_cap *cap, unsigned nss)
{
    if (!cap->nss_ratio_enabled) return nss;
    switch (cap->nss_ratio_info) {
    case WMI_NSS_RATIO_1BY2_NSS: return nss/2;
    case WMI_NSS_RATIO_1_NSS: return nss;
    default: return 0; /* Unsupported ratios must not imply full NSS. */
    }
}

void
qwx_phy_setup_caps(struct qwx_softc *sc)
{
    struct ieee80211com *ic=&sc->sc_ic;
    const struct ath11k_pdev_cap *cap=NULL;
    for (int i=0;i<sc->num_radios;++i)
        if (sc->pdevs[i].cap.supported_bands & WMI_HOST_WLAN_5G_CAP) {
            cap=&sc->pdevs[i].cap; break;
        }
    if (!cap && sc->num_radios) cap=&sc->pdevs[0].cap;
    if (!cap) return;
    unsigned tx=MIN(qwx_phy_chains(cap->tx_chain_mask), 8);
    unsigned rx=MIN(qwx_phy_chains(cap->rx_chain_mask), 8);
    if (!tx || !rx) return;
    ic->ic_he_6ghz_capa=(((cap->vht_cap>>23)&7)<<3) |
        (MIN(cap->vht_cap&3,2)<<6) | (3U<<9);
    if (cap->vht_cap & (1U<<28)) ic->ic_he_6ghz_capa|=1U<<12;
    if (cap->vht_cap & (1U<<29)) ic->ic_he_6ghz_capa|=1U<<13;
    ic->ic_vhtcaps=0;
    ic->ic_vht_rxmcs=ic->ic_vht_txmcs=0xffff;
    memset(ic->ic_he_mac_cap,0,sizeof(ic->ic_he_mac_cap));
    memset(ic->ic_he_phy_cap,0,sizeof(ic->ic_he_phy_cap));
    ic->ic_he_rxmcs_80=ic->ic_he_txmcs_80=0xffff;
    ic->ic_he_rxmcs_160=ic->ic_he_txmcs_160=0xffff;
    ic->ic_he_rxmcs_80p80=ic->ic_he_txmcs_80p80=0xffff;
    if ((cap->supported_bands & WMI_HOST_WLAN_5G_CAP) && cap->vht_cap &&
        isset(sc->wmi.svc_map,WMI_TLV_SERVICE_11AC)) {
        ic->ic_vhtcaps=cap->vht_cap;
        /* No TXBF configuration is implemented yet. Do not advertise it. */
        ic->ic_vhtcaps &= ~(IEEE80211_VHTCAP_SU_BEAMFORMER |
            IEEE80211_VHTCAP_SU_BEAMFORMEE | IEEE80211_VHTCAP_MU_BEAMFORMER |
            IEEE80211_VHTCAP_MU_BEAMFORMEE | IEEE80211_VHTCAP_BEAMFORMEE_STS_MASK |
            IEEE80211_VHTCAP_NUM_STS_MASK | IEEE80211_VHTCAP_EXT_NSS_BW_MASK);
        unsigned width=(ic->ic_vhtcaps & IEEE80211_VHTCAP_CHAN_WIDTH_MASK) >>
            IEEE80211_VHTCAP_CHAN_WIDTH_SHIFT;
        ic->ic_vhtcaps &= ~IEEE80211_VHTCAP_CHAN_WIDTH_MASK;
        if (width && qwx_phy_nss160(cap,MIN(tx,rx)))
            ic->ic_vhtcaps |= IEEE80211_VHTCAP_CHAN_WIDTH_160 <<
                IEEE80211_VHTCAP_CHAN_WIDTH_SHIFT;
        else ic->ic_vhtcaps &= ~IEEE80211_VHTCAP_SGI160;
        if (tx<2) ic->ic_vhtcaps &= ~IEEE80211_VHTCAP_TX_STBC;
        ic->ic_vht_txmcs=qwzmac_mcs_map(tx,IEEE80211_VHT_MCS_0_9);
        ic->ic_vht_rxmcs=qwzmac_mcs_map(rx,IEEE80211_VHT_MCS_0_9);
        ic->ic_vht_tx_max_lgi_mbit_s=ic->ic_vht_rx_max_lgi_mbit_s=0;
    }
    if (isset(sc->wmi.svc_map,WMI_TLV_SERVICE_11AX)) {
        int band=(cap->supported_bands & WMI_HOST_WLAN_5G_CAP) ? 1 : 0;
        const struct ath11k_band_cap *b=&cap->band[band];
        memcpy(ic->ic_he_mac_cap,b->he_cap_info,sizeof(ic->ic_he_mac_cap));
        memcpy(ic->ic_he_phy_cap,b->he_cap_phy_info,sizeof(ic->ic_he_phy_cap));
        /* A single net80211 capability record is shared by both bands. */
        if ((cap->supported_bands & (WMI_HOST_WLAN_2G_CAP | WMI_HOST_WLAN_5G_CAP)) ==
            (WMI_HOST_WLAN_2G_CAP | WMI_HOST_WLAN_5G_CAP)) {
            const uint8_t *mac=(const uint8_t *)cap->band[0].he_cap_info;
            const uint8_t *phy=(const uint8_t *)cap->band[0].he_cap_phy_info;
            for (unsigned i=0;i<sizeof(ic->ic_he_mac_cap);++i) ic->ic_he_mac_cap[i]&=mac[i];
            for (unsigned i=1;i<sizeof(ic->ic_he_phy_cap);++i) ic->ic_he_phy_cap[i]&=phy[i];
            ic->ic_he_phy_cap[0] |= phy[0] & IEEE80211_HE_PHYCAP0_CHAN_WIDTH_40_IN_2G;
        }
        /* No TWT scheduling, dynamic fragmentation, or beamforming control. */
        ic->ic_he_mac_cap[0] &= ~0x1e;
        /* 16us is conservative in both bands; padding is a minimum and
         * must not be combined with a bitwise AND of encoded values. */
        ic->ic_he_mac_cap[1] = 0x08;
        ic->ic_he_mac_cap[2] &= ~0x10; /* broadcast TWT */
        ic->ic_he_mac_cap[3] &= ~0x60; /* A-MSDU fragmentation, flexible TWT */
        ic->ic_he_phy_cap[3] &= ~0x80;
        ic->ic_he_phy_cap[4] = 0;
        ic->ic_he_phy_cap[5] = 0;
        ic->ic_he_phy_cap[6] &= ~0x1f;
        ic->ic_he_phy_cap[7] &= ~0x38;
        /* Use conservative 16us padding instead of unencoded firmware PPE. */
        ic->ic_he_phy_cap[6] &= ~0x80;
        ic->ic_he_phy_cap[9]=(ic->ic_he_phy_cap[9]&~0xc0)|0x80;
        ic->ic_he_phy_cap[0] &= ~IEEE80211_HE_PHYCAP0_CHAN_WIDTH_8080_IN_5G;
        if (!qwx_phy_nss160(cap,MIN(tx,rx)))
            ic->ic_he_phy_cap[0] &= ~IEEE80211_HE_PHYCAP0_CHAN_WIDTH_160_IN_5G;
        ic->ic_he_txmcs_80=qwzmac_mcs_map(tx,IEEE80211_HE_MCS_0_11);
        ic->ic_he_rxmcs_80=qwzmac_mcs_map(rx,IEEE80211_HE_MCS_0_11);
        if (ic->ic_he_phy_cap[0] & IEEE80211_HE_PHYCAP0_CHAN_WIDTH_160_IN_5G) {
            ic->ic_he_txmcs_160=qwzmac_mcs_map(qwx_phy_nss160(cap,tx),IEEE80211_HE_MCS_0_11);
            ic->ic_he_rxmcs_160=qwzmac_mcs_map(qwx_phy_nss160(cap,rx),IEEE80211_HE_MCS_0_11);
        }
    }
    qwx_phy_setup_channels(sc);
}

void
qwx_phy_setup_channels(struct qwx_softc *sc)
{
    struct ieee80211com *ic=&sc->sc_ic;
    for (unsigned i=1;i<=IEEE80211_CHAN_MAX;++i) {
        struct ieee80211_channel *c=&ic->ic_channels[i];
        c->ic_flags &= ~IEEE80211_CHAN_VHT;
        c->ic_xflags &= ~IEEE80211_CHANX_HE;
        if (!c->ic_flags) continue;
        if (IEEE80211_IS_CHAN_5GHZ(c) && ic->ic_vhtcaps &&
            ic->ic_vht_txmcs!=0xffff) c->ic_flags |= IEEE80211_CHAN_VHT;
        int he=IEEE80211_IS_CHAN_5GHZ(c) ?
            !!(ic->ic_he_phy_cap[0] & IEEE80211_HE_PHYCAP0_CHAN_WIDTH_40_80_IN_5G) :
            isset(sc->wmi.svc_map,WMI_TLV_SERVICE_11AX);
        if (he && ic->ic_he_txmcs_80!=0xffff) c->ic_xflags |= IEEE80211_CHANX_HE;
    }
}

static int
qwx_phy_segment_allowed(struct ieee80211com *ic, unsigned primary,
    unsigned center, unsigned width)
{
    if (!qwzmac_center_valid(primary,center,width)) return 0;
    int first=(int)center-(int)(width/10)+2;
    for (unsigned i=0;i<width/20;++i) {
        int ch=first+4*(int)i;
        if (ch<=0 || ch>IEEE80211_CHAN_MAX) return 0;
        struct ieee80211_channel *c=&ic->ic_channels[ch];
        if (!c->ic_flags || !IEEE80211_IS_CHAN_5GHZ(c) ||
            (width==160 ? !IEEE80211_CHAN_160MHZ_ALLOWED(c) :
            !IEEE80211_CHAN_80MHZ_ALLOWED(c))) return 0;
    }
    return 1;
}

/* Match ath11k's 5 GHz AUTO_BW correction. Adjacent regulatory ranges may
 * form one wider segment (e.g. two FCC 80 MHz rules). Explicit width bans,
 * unavailable subchannels and the firmware's band limit remain authoritative.
 * No rule is invented and no country code is changed. */
void
qwx_phy_reg_channels(struct qwx_softc *sc, const struct cur_regulatory_info *info)
{
    struct ieee80211com *ic=&sc->sc_ic;
    struct qwzmac_phy_diagnostics *diag=&sc->phy_diag;
    unsigned count=info->num_5ghz_reg_rules;
    if (!count || !info->reg_rules_5ghz_ptr) return;
    diag->max_bw_5ghz=info->max_bw_5ghz;
    diag->reg_rule_count=MIN(count,QWZMAC_PHY_DIAG_RULES);
    memset(diag->rules,0,sizeof(diag->rules));
    for (unsigned i=0;i<diag->reg_rule_count;++i) {
        const struct cur_reg_rule *r=&info->reg_rules_5ghz_ptr[i];
        diag->rules[i]=(struct qwzmac_phy_reg_rule){r->start_freq,r->end_freq,r->max_bw,r->flags};
    }
    /* Recompute widths from this event, including channels no longer covered
     * by a usable rule. Never inherit a prior 160 MHz permission. */
    for (unsigned ch=36;ch<=IEEE80211_CHAN_MAX;++ch)
        if (IEEE80211_IS_CHAN_5GHZ(&ic->ic_channels[ch]))
            ic->ic_channels[ch].ic_xflags &= ~(IEEE80211_CHANX_80MHZ|IEEE80211_CHANX_160MHZ);
    for (unsigned i=0;i<count;++i) {
        const struct cur_reg_rule *rule=&info->reg_rules_5ghz_ptr[i];
        if (rule->start_freq<5170 || rule->end_freq>5895 ||
            rule->start_freq>=rule->end_freq ||
            (rule->flags & (REGULATORY_CHAN_DISABLED|REGULATORY_CHAN_NO_OFDM))) continue;
        unsigned low=rule->start_freq, high=rule->end_freq;
        /* Rules may be unsorted. Bounded fixed-point union of touching ranges. */
        for (unsigned pass=0;pass<count;++pass) {
            unsigned oldlow=low, oldhigh=high;
            for (unsigned j=0;j<count;++j) {
                const struct cur_reg_rule *r=&info->reg_rules_5ghz_ptr[j];
                if (r->start_freq<5170 || r->end_freq>5895 || r->start_freq>=r->end_freq ||
                    (r->flags & (REGULATORY_CHAN_DISABLED|REGULATORY_CHAN_NO_OFDM)) ||
                    r->start_freq>high || r->end_freq<low) continue;
                low=MIN(low,r->start_freq); high=MAX(high,r->end_freq);
            }
            if (oldlow==low && oldhigh==high) break;
        }
        unsigned band_limit=info->max_bw_5ghz ? info->max_bw_5ghz : rule->max_bw;
        unsigned bw=MIN(high-low,band_limit);
        if (rule->flags & REGULATORY_CHAN_NO_160MHZ) bw=MIN(bw,80);
        if (rule->flags & REGULATORY_CHAN_NO_80MHZ) bw=MIN(bw,40);
        if (rule->flags & REGULATORY_CHAN_NO_HT40) bw=MIN(bw,20);
        for (unsigned ch=36;ch<=IEEE80211_CHAN_MAX;++ch) {
            struct ieee80211_channel *c=&ic->ic_channels[ch];
            if (!c->ic_flags || !IEEE80211_IS_CHAN_5GHZ(c) ||
                c->ic_freq<rule->start_freq+10 || c->ic_freq+10>rule->end_freq) continue;
            c->ic_xflags &= ~(IEEE80211_CHANX_80MHZ|IEEE80211_CHANX_160MHZ);
            if (bw>=80) c->ic_xflags |= IEEE80211_CHANX_80MHZ;
            if (bw>=160) c->ic_xflags |= IEEE80211_CHANX_160MHZ;
        }
    }
    /* Intersect overlapping prohibitions, independently of rule ordering. */
    for (unsigned ch=36;ch<=IEEE80211_CHAN_MAX;++ch) {
        struct ieee80211_channel *c=&ic->ic_channels[ch];
        if (!c->ic_flags || !IEEE80211_IS_CHAN_5GHZ(c)) continue;
        for (unsigned i=0;i<count;++i) {
            const struct cur_reg_rule *r=&info->reg_rules_5ghz_ptr[i];
            if (r->start_freq>=r->end_freq || c->ic_freq<r->start_freq+10 ||
                c->ic_freq+10>r->end_freq) continue;
            if (r->flags & (REGULATORY_CHAN_DISABLED|REGULATORY_CHAN_NO_OFDM)) {
                c->ic_freq=c->ic_flags=c->ic_xflags=0; break;
            }
            if (r->flags & (REGULATORY_CHAN_RADAR|REGULATORY_CHAN_NO_IR|REGULATORY_CHAN_INDOOR_ONLY))
                c->ic_flags |= IEEE80211_CHAN_PASSIVE;
            if (r->flags & REGULATORY_CHAN_NO_160MHZ) c->ic_xflags &= ~IEEE80211_CHANX_160MHZ;
            if (r->flags & REGULATORY_CHAN_NO_80MHZ)
                c->ic_xflags &= ~(IEEE80211_CHANX_80MHZ|IEEE80211_CHANX_160MHZ);
            if (r->flags & REGULATORY_CHAN_NO_HT40) {
                c->ic_flags &= ~IEEE80211_CHAN_40MHZ;
                c->ic_xflags &= ~(IEEE80211_CHANX_80MHZ|IEEE80211_CHANX_160MHZ);
            }
        }
    }
}

/* One channel plan for VDEV start, peer association, and user-visible width.
 * Before ASSOC response use the scanned capabilities; afterwards only use
 * the negotiated flags. Reject 80+80 and malformed centers, fall back to HT.
 */
static unsigned
qwx_phy_channel_limited(struct qwx_softc *sc, struct ieee80211_node *ni,
    struct wmi_channel_arg *out, unsigned ceiling, int provisional)
{
    struct ieee80211com *ic=&sc->sc_ic;
    struct ieee80211_channel *c=ni->ni_chan;
    memset(out,0,sizeof(*out));
    if (!c || c==IEEE80211_CHAN_ANYC || !c->ic_freq) return 0;
    if (IEEE80211_IS_CHAN_6GHZ(c)) {
        int usable=(ic->ic_flags&IEEE80211_F_HEON) && IEEE80211_CHAN_HE(c) &&
            ieee80211_node_supports_he(ni) && ni->ni_he_6ghz_op_valid &&
            qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_he_txmcs_80,ni->ni_he_rxmcs_80)) &&
            qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_he_rxmcs_80,ni->ni_he_txmcs_80));
        if (!usable || (!provisional && !(ni->ni_flags&IEEE80211_NODE_HE))) return 0;
        unsigned center=0, width=qwzmac_6_operation(ni->ni_he_6ghz_op,c->ic_freq,&center);
        unsigned both=ic->ic_he_phy_cap[0]&ni->ni_he_phy_cap[0];
        unsigned ap_width=width;
        int wide=!!(both&IEEE80211_HE_PHYCAP0_CHAN_WIDTH_40_80_IN_5G);
        int wide160=wide && (both&IEEE80211_HE_PHYCAP0_CHAN_WIDTH_160_IN_5G) &&
            qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_he_txmcs_160,ni->ni_he_rxmcs_160)) &&
            qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_he_rxmcs_160,ni->ni_he_txmcs_160));
        struct qwzmac_6_profile profile;
        int have_profile=qwzmac_6_profile(&sc->six_join_bss,&profile) &&
            sc->six_join_bss.freq_mhz==c->ic_freq &&
            IEEE80211_ADDR_EQ(sc->six_join_bss.bssid,ni->ni_bssid);
        while (width) {
            unsigned power_index=width==160 ? 3 : width==80 ? 2 : width==40 ? 1 : 0;
            if ((width!=40 || ap_width==40) &&
                (!have_profile || profile.power[power_index]>=0) && (!ceiling || width<=ceiling) && (width<=20 || wide) &&
                (width<160 || wide160) &&
                qwzmac_6_tx_allowed(&sc->sixghz,c->ic_freq,center,width,
                    (ni->ni_he_6ghz_op[1]>>3)&7)) break;
            if (width==20) return 0;
            center=qwzmac_6_narrow_center(c->ic_freq,center,width);width/=2;
        }
        if (!width) return 0;
        out->freq=c->ic_freq;out->band_center_freq1=center;
        out->allow_he=1;out->ht40plus=width>=40 && c->ic_freq<center;
        out->mode=width==160 ? MODE_11AX_HE160 : width==80 ? MODE_11AX_HE80 :
            width==40 ? MODE_11AX_HE40 : MODE_11AX_HE20;
        return width;
    }
    int five=IEEE80211_IS_CHAN_5GHZ(c);
    int before=provisional && ic->ic_state<IEEE80211_S_ASSOC;
    int ht=!!(ni->ni_flags & IEEE80211_NODE_HT) ||
        (before && (ic->ic_flags & IEEE80211_F_HTON) && ieee80211_node_supports_ht(ni));
    int vht=ht && five && IEEE80211_IS_CHAN_AC(c) &&
        qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_vht_txmcs,ni->ni_vht_rxmcs)) &&
        qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_vht_rxmcs,ni->ni_vht_txmcs)) &&
        ((ni->ni_flags & IEEE80211_NODE_VHT) ||
        (before && (ic->ic_flags & IEEE80211_F_VHTON) && ieee80211_node_supports_vht(ni)));
    int he=ht && IEEE80211_CHAN_HE(c) &&
        qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_he_txmcs_80,ni->ni_he_rxmcs_80)) &&
        qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_he_rxmcs_80,ni->ni_he_txmcs_80)) &&
        ((ni->ni_flags & IEEE80211_NODE_HE) ||
        (before && (ic->ic_flags & IEEE80211_F_HEON) && ieee80211_node_supports_he(ni)));
    unsigned width=20, center=0, primary=ieee80211_chan2ieee(ic,c);
    uint8_t sco=ni->ni_htop0 & IEEE80211_HTOP0_SCO_MASK;
    int secondary=(int)primary+(sco==IEEE80211_HTOP0_SCO_SCA ? 4 : -4);
    if ((!ceiling || ceiling>=40) && ht && (ic->ic_htcaps & IEEE80211_HTCAP_CBW20_40) &&
        IEEE80211_CHAN_40MHZ_ALLOWED(c) && ieee80211_node_supports_ht_chan40(ni) &&
        (sco==IEEE80211_HTOP0_SCO_SCA || sco==IEEE80211_HTOP0_SCO_SCB) &&
        secondary>0 && secondary<=IEEE80211_CHAN_MAX &&
        ic->ic_channels[secondary].ic_flags &&
        IEEE80211_CHAN_40MHZ_ALLOWED(&ic->ic_channels[secondary])) width=40;
    if (he && width==40 && !((ic->ic_he_phy_cap[0] & ni->ni_he_phy_cap[0]) &
        (five ? IEEE80211_HE_PHYCAP0_CHAN_WIDTH_40_80_IN_5G :
        IEEE80211_HE_PHYCAP0_CHAN_WIDTH_40_IN_2G))) width=20;
    if (five && (vht || he) && (ni->ni_flags & IEEE80211_NODE_VHTCAP)) {
        unsigned op_width=ni->ni_vht_chan_width;
        center=ni->ni_vht_chan_center_freq_idx0;
        if (ni->ni_vht_raw_valid) {
            op_width=ni->ni_vht_raw_op[0]; center=ni->ni_vht_raw_op[1];
            int diff=(int)center-(int)ni->ni_vht_raw_op[2];
            if (diff<0) diff=-diff;
            if (op_width==IEEE80211_VHTOP0_CHAN_WIDTH_80 &&
                ni->ni_vht_raw_op[2] && diff==8) {
                op_width=IEEE80211_VHTOP0_CHAN_WIDTH_160;
                center=ni->ni_vht_raw_op[2];
            }
        }
        unsigned local_width=(ic->ic_vhtcaps & IEEE80211_VHTCAP_CHAN_WIDTH_MASK) >>
            IEEE80211_VHTCAP_CHAN_WIDTH_SHIFT;
        unsigned peer_width=(ni->ni_vhtcaps & IEEE80211_VHTCAP_CHAN_WIDTH_MASK) >>
            IEEE80211_VHTCAP_CHAN_WIDTH_SHIFT;
        int vht160=(local_width==IEEE80211_VHTCAP_CHAN_WIDTH_160 ||
            local_width==IEEE80211_VHTCAP_CHAN_WIDTH_160_8080) &&
            (peer_width==IEEE80211_VHTCAP_CHAN_WIDTH_160 ||
            peer_width==IEEE80211_VHTCAP_CHAN_WIDTH_160_8080);
        int he160=he && ((ic->ic_he_phy_cap[0] & ni->ni_he_phy_cap[0]) &
            IEEE80211_HE_PHYCAP0_CHAN_WIDTH_160_IN_5G) &&
            qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_he_txmcs_160,ni->ni_he_rxmcs_160)) &&
            qwzmac_mcs_nss(qwzmac_mcs_intersect(ic->ic_he_rxmcs_160,ni->ni_he_txmcs_160));
        if ((!ceiling || ceiling>=160) && op_width==IEEE80211_VHTOP0_CHAN_WIDTH_160 &&
            qwx_phy_segment_allowed(ic,primary,center,160) &&
            (he ? he160 : vht160)) width=160;
        else {
            if (op_width==IEEE80211_VHTOP0_CHAN_WIDTH_160)
                center=primary<center ? center-8 : center+8;
            if ((!ceiling || ceiling>=80) && (op_width==IEEE80211_VHTOP0_CHAN_WIDTH_80 ||
                op_width==IEEE80211_VHTOP0_CHAN_WIDTH_160) &&
                (!he || ((ic->ic_he_phy_cap[0] & ni->ni_he_phy_cap[0]) &
                IEEE80211_HE_PHYCAP0_CHAN_WIDTH_40_80_IN_5G)) &&
                qwx_phy_segment_allowed(ic,primary,center,80)) width=80;
        }
    }
    out->freq=c->ic_freq;
    out->band_center_freq1=width>=80 ? ieee80211_ieee2mhz(center,IEEE80211_CHAN_5GHZ) :
        width==40 ? c->ic_freq+(sco==IEEE80211_HTOP0_SCO_SCA ? 10 : -10) : c->ic_freq;
    out->allow_ht=ht; out->allow_vht=vht; out->allow_he=he;
    out->ht40plus=width>=40 && sco==IEEE80211_HTOP0_SCO_SCA;
    if (he) out->mode=five ? (width==160 ? MODE_11AX_HE160 : width==80 ? MODE_11AX_HE80 :
        width==40 ? MODE_11AX_HE40 : MODE_11AX_HE20) :
        (width==40 ? MODE_11AX_HE40_2G : MODE_11AX_HE20_2G);
    else if (vht) out->mode=width==160 ? MODE_11AC_VHT160 : width==80 ? MODE_11AC_VHT80 :
        width==40 ? MODE_11AC_VHT40 : MODE_11AC_VHT20;
    else if (ht) out->mode=five ? (width==40 ? MODE_11NA_HT40 : MODE_11NA_HT20) :
        (width==40 ? MODE_11NG_HT40 : MODE_11NG_HT20);
    else out->mode=five ? MODE_11A : (ni->ni_flags & IEEE80211_NODE_ERP) ? MODE_11G : MODE_11B;
    return width;
}

unsigned
qwx_phy_channel_advertised(struct qwx_softc *sc, struct ieee80211_node *ni,
    struct wmi_channel_arg *out)
{
    return qwx_phy_channel_limited(sc,ni,out,0,1);
}

static unsigned
qwx_phy_active_ceiling(struct qwx_softc *sc, struct ieee80211_node *ni)
{
    /* A wider beacon is permission for the AP, not a new association for us.
     * Keep using the width actually started in firmware until reconnect. */
    unsigned ceiling=sc->sc_ic.ic_state==IEEE80211_S_RUN && sc->sc_vif.is_up ?
        sc->sc_vif.started_width : 0;
    if (sc->phy_retry_width && IEEE80211_ADDR_EQ(sc->phy_retry_bssid,ni->ni_macaddr))
        ceiling=ceiling ? MIN(ceiling,sc->phy_retry_width) : sc->phy_retry_width;
    return ceiling;
}

unsigned
qwx_phy_channel(struct qwx_softc *sc, struct ieee80211_node *ni,
    struct wmi_channel_arg *out)
{
    return qwx_phy_channel_limited(sc,ni,out,qwx_phy_active_ceiling(sc,ni),1);
}

/* VDEV receive width may use scanned AP capabilities before association.
 * A firmware peer command must instead agree with the negotiated flags and
 * rate tables actually supplied by its builders. net80211 sets these flags
 * only after the association response. In particular, never send HE160 with
 * no HE flag or HE MCS entries during AUTH -> ASSOC. */
unsigned
qwx_phy_peer_channel(struct qwx_softc *sc, struct ieee80211_node *ni,
    struct wmi_channel_arg *out)
{
    return qwx_phy_channel_limited(sc,ni,out,qwx_phy_active_ceiling(sc,ni),0);
}

/* A failed 160 MHz peer association must not trap auto-join in a reset loop.
 * Retry the same AP at its validated primary 80 MHz, through the existing
 * serialized init path. This does not change regulatory permissions or the
 * advertised AP capabilities, and does not limit another BSSID. */
void
qwx_phy_association_failed(struct qwx_softc *sc, struct ieee80211_node *ni)
{
    struct wmi_channel_arg channel;
    if (!ni || sc->sc_vif.started_width!=160 ||
        qwx_phy_channel(sc,ni,&channel)<=80) return;
    IEEE80211_ADDR_COPY(sc->phy_retry_bssid,ni->ni_macaddr);
    sc->phy_retry_width=80;
    ++sc->phy_diag.assoc_fallbacks;
    sc->phy_diag.assoc_fallback_width=80;
}

/* RX may observe a transient/malformed operation or an AP that permits wider
 * channels than this association. Never reset for an upgrade. A real shrink
 * must persist for >=3 home-channel observations spanning at least 500 ms.
 * Returns a single recovery request, serviced on the existing init task. */
int
qwx_phy_width_change(struct qwx_softc *sc, struct ieee80211_node *ni, uint64_t now)
{
    struct qwx_vif *v=&sc->sc_vif;
    struct wmi_channel_arg target;
    unsigned width=qwx_phy_channel_advertised(sc,ni,&target);
    if (!v->is_up || !v->started_width || sc->sc_ic.ic_state!=IEEE80211_S_RUN ||
        sc->scan.state!=ATH11K_SCAN_IDLE || (sc->sc_ic.ic_flags & IEEE80211_F_BGSCAN) ||
        !width || width>=v->started_width) {
        if (width>v->started_width && v->is_up) ++sc->phy_diag.width_upgrades_held;
        v->width_pending_count=0;
        return 0;
    }
    if (v->width_recovery_queued) return 0;
    if (!v->width_pending_count || v->width_pending!=width ||
        v->width_pending_center!=target.band_center_freq1) {
        v->width_pending=width; v->width_pending_center=target.band_center_freq1;
        v->width_pending_count=1; v->width_pending_since=now;
        return 0;
    }
    if (v->width_pending_count<3) ++v->width_pending_count;
    if (v->width_pending_count<3 || now-v->width_pending_since<500000000ULL) return 0;
    v->width_recovery_queued=1;
    ++sc->phy_diag.width_recoveries;
    return 1;
}

static void
qwx_phy_bw_nss(struct qwx_softc *sc, struct ieee80211_node *ni,
    struct peer_assoc_params *arg, unsigned width)
{
    if (width!=160) return;
    struct qwx_pdev *pdev=qwx_get_pdev_for_chan(sc,ni->ni_chan);
    /* Ratio describes local RF capability, not the peer's stream count.
     * A one-stream AP must not turn a two-chain 1/2-ratio radio into zero. */
    unsigned local=pdev ? qwx_phy_chains(pdev->cap.tx_chain_mask) : 0;
    unsigned nss=pdev ? MIN(arg->peer_nss,qwx_phy_nss160(&pdev->cap,local)) : 0;
    if (nss) {
        arg->peer_nss=MIN(arg->peer_nss,nss);
        arg->peer_bw_rxnss_override=BIT(31) | ((nss-1)&7);
    }
}

void
qwx_peer_assoc_h_vht(struct qwx_softc *sc, struct qwx_vif *arvif,
    struct ieee80211_node *ni, struct peer_assoc_params *arg)
{
    struct ieee80211com *ic=&sc->sc_ic;
    struct wmi_channel_arg ch;
    unsigned width=qwx_phy_peer_channel(sc,ni,&ch);
    (void)arvif;
    if (!(ni->ni_flags & IEEE80211_NODE_VHT) || !ch.allow_vht) return;
    arg->vht_flag=arg->vht_capable=true;
    arg->peer_vht_caps=ni->ni_vhtcaps;
    unsigned exp=(ni->ni_vhtcaps & IEEE80211_VHTCAP_MAX_AMPDU_LEN_MASK) >>
        IEEE80211_VHTCAP_MAX_AMPDU_LEN_SHIFT;
    arg->peer_max_mpdu=MAX(arg->peer_max_mpdu,(1U<<(13+exp))-1);
    arg->bw_80=width==80; arg->bw_160=width==160;
    arg->rx_max_rate=ni->ni_vht_rx_max_lgi_mbit_s;
    arg->tx_max_rate=ni->ni_vht_tx_max_lgi_mbit_s;
    arg->rx_mcs_set=qwzmac_mcs_intersect(ni->ni_vht_rxmcs,ic->ic_vht_txmcs);
    arg->tx_mcs_set=qwzmac_mcs_intersect(ni->ni_vht_txmcs,ic->ic_vht_rxmcs);
    /* Linux ath11k: bit24 explicitly disables non-standard VHT MCS10/11. */
    arg->tx_mcs_set |= BIT(24);
    arg->peer_nss=qwzmac_mcs_nss(arg->rx_mcs_set);
    arg->tx_max_mcs_nss=0xff;
    qwx_phy_bw_nss(sc,ni,arg,width);
}

void
qwx_peer_assoc_h_he(struct qwx_softc *sc, struct qwx_vif *arvif,
    struct ieee80211_node *ni, struct peer_assoc_params *arg)
{
    struct ieee80211com *ic=&sc->sc_ic;
    struct wmi_channel_arg ch;
    unsigned width=qwx_phy_peer_channel(sc,ni,&ch);
    (void)arvif;
    if (!(ni->ni_flags & IEEE80211_NODE_HE) || !ch.allow_he) return;
    arg->he_flag=true;
    arg->bw_40=width==40;arg->bw_80=width==80; arg->bw_160=width==160;
    memcpy(arg->peer_he_cap_macinfo,ni->ni_he_mac_cap,sizeof(ni->ni_he_mac_cap));
    memcpy(arg->peer_he_cap_phyinfo,ni->ni_he_phy_cap,sizeof(ni->ni_he_phy_cap));
    arg->peer_he_ops=ni->ni_he_oper_params[0] | (ni->ni_he_oper_params[1]<<8) |
        (ni->ni_he_oper_params[2]<<16);
    unsigned exp=(ni->ni_he_mac_cap[3]>>3)&3;
    if (exp) arg->peer_max_mpdu=(1U<<((arg->vht_flag ? 20 : 16)+exp))-1;
    if (ni->ni_he_phy_cap[6] & 0x80) {
        if (!qwzmac_ppe_decode(ni->ni_he_ppe,ni->ni_he_ppe_len,
            &arg->peer_ppet.numss_m1,&arg->peer_ppet.ru_bit_mask,
            arg->peer_ppet.ppet16_ppet8_ru3_ru0)) {
            /* The parser rejects malformed PPE before HE negotiation. */
            arg->he_flag=false; return;
        }
    }
    /* These are peer RX/TX maps. WMI serialization swaps them as Linux does. */
    arg->peer_he_rx_mcs_set[0]=qwzmac_mcs_intersect(ni->ni_he_rxmcs_80,ic->ic_he_txmcs_80);
    arg->peer_he_tx_mcs_set[0]=qwzmac_mcs_intersect(ni->ni_he_txmcs_80,ic->ic_he_rxmcs_80);
    arg->peer_he_mcs_count=1;
    unsigned idx=0;
    if (width==160) {
        idx=1;
        arg->peer_he_rx_mcs_set[1]=qwzmac_mcs_intersect(ni->ni_he_rxmcs_160,ic->ic_he_txmcs_160);
        arg->peer_he_tx_mcs_set[1]=qwzmac_mcs_intersect(ni->ni_he_txmcs_160,ic->ic_he_rxmcs_160);
        arg->peer_he_mcs_count=2;
    }
    arg->peer_nss=qwzmac_mcs_nss(arg->peer_he_rx_mcs_set[idx]);
    if (IEEE80211_IS_CHAN_6GHZ(ni->ni_chan)) {
        /* Linux ath11k_peer_assoc_h_he_6ghz: HE has no HT/VHT IE in 6 GHz. */
        arg->peer_he_caps_6ghz=ni->ni_he_6ghz_capa;
        arg->peer_mpdu_density=qwx_parse_mpdudensity(ni->ni_he_6ghz_capa&7);
        unsigned factor=((ni->ni_he_6ghz_capa>>3)&7)+exp;
        arg->peer_max_mpdu=(1U<<(13+factor))-1;
        arg->static_mimops_flag=((ni->ni_he_6ghz_capa>>9)&3)==0;
        arg->dynamic_mimops_flag=((ni->ni_he_6ghz_capa>>9)&3)==1;
    }
    qwx_phy_bw_nss(sc,ni,arg,width);
}

/* PPDU USER_RATE supplies the NSS missing from the WBM completion descriptor.
 * No allocation, no firmware command, no dependence on debug logging.
 */
void
qwx_phy_ppdu(struct qwx_softc *sc, struct mbuf *m)
{
    struct ieee80211com *ic=&sc->sc_ic;
    struct ieee80211_node *ni=ic->ic_bss;
    struct qwzmac_phy_diagnostics *d=&sc->phy_diag;
    struct ath11k_htt_ppdu_stats_msg hdr;
    ++d->ppdu_messages;
    d->last_packet_size=m->m_pkthdr.len;
    if (!ni || ic->ic_state!=IEEE80211_S_RUN) { ++d->ppdu_not_run; return; }
    if (m->m_pkthdr.len<(int)sizeof(hdr)) { ++d->ppdu_malformed; return; }
    m_copydata(m,0,sizeof(hdr),&hdr);
    struct qwx_pdev *pdev=qwx_get_pdev_for_chan(sc,ni->ni_chan);
    unsigned pdev_id=FIELD_GET(HTT_T2H_PPDU_STATS_INFO_PDEV_ID,hdr.info);
    /* WCN6855 collapses both physical MACs into one SoC-level pdev.
     * Match Linux's single_pdev_only routing before checking peer identity. */
    if (!pdev || (!sc->hw_params.single_pdev_only && pdev_id!=pdev->pdev_id)) {
        ++d->ppdu_wrong_pdev; return;
    }
    struct wmi_channel_arg channel;
    unsigned negotiated_width=qwx_phy_channel(sc,ni,&channel);
    unsigned remaining=FIELD_GET(HTT_T2H_PPDU_STATS_INFO_PAYLOAD_SIZE,hdr.info);
    d->last_payload_size=remaining;
    if (remaining>(unsigned)m->m_pkthdr.len-sizeof(hdr)) { ++d->ppdu_malformed; return; }
    struct qwx_node *nq=(struct qwx_node *)ni;
    struct { uint64_t bps; unsigned phy,width,mcs,nss,gi,ru; } sample={0};
    unsigned offset=sizeof(hdr);
    while (remaining>=4) {
        uint32_t tlv;
        m_copydata(m,offset,4,&tlv);
        unsigned length=FIELD_GET(HTT_TLV_LEN,tlv);
        d->last_tag=FIELD_GET(HTT_TLV_TAG,tlv); d->last_tlv_size=length;
        offset+=4; remaining-=4;
        if (length>remaining) { ++d->ppdu_malformed; return; }
        if (FIELD_GET(HTT_TLV_TAG,tlv)==HTT_PPDU_STATS_TAG_USR_RATE &&
            length>=sizeof(struct htt_ppdu_stats_user_rate)) {
            struct htt_ppdu_stats_user_rate rate;
            m_copydata(m,offset,sizeof(rate),&rate);
            ++d->user_rates;
            d->last_rate_flags=rate.rate_flags; d->last_rate_info1=rate.info1;
            d->last_peer=rate.sw_peer_id; d->expected_peer=nq->peer_id;
            unsigned phy=HTT_USR_RATE_PREAMBLE(rate.rate_flags)+1;
            unsigned bw=HTT_USR_RATE_BW(rate.rate_flags);
            unsigned nss=HTT_USR_RATE_NSS(rate.rate_flags)+1;
            unsigned mcs=HTT_USR_RATE_MCS(rate.rate_flags);
            unsigned gi=HTT_USR_RATE_GI(rate.rate_flags);
            static const unsigned gi_ns[]={800,400,1600,3200};
            if (rate.sw_peer_id!=nq->peer_id) ++d->wrong_peer;
            else if (phy<=2 && bw==2 && nss==1) {
                uint64_t bps=qwzmac_legacy_rate(phy-1,mcs);
                if (bps) {
                    sample.bps=bps; sample.phy=phy-1; sample.width=20;
                    sample.mcs=0; sample.nss=1; sample.gi=0; sample.ru=0;
                } else ++d->unsupported_rate;
            }
            else if (phy>=3 && phy<=5 && bw>=2 && bw<=5 && gi<4) {
                unsigned width=20U<<(bw-2);
                unsigned ru=0;
                if (phy==3) mcs+=8*(nss-1);
                uint64_t bps=qwzmac_phy_rate(phy,width,mcs,nss,gi_ns[gi],
                    HTT_USR_RATE_DCM(rate.rate_flags));
                if (phy==5 && FIELD_GET(HTT_PPDU_STATS_USER_RATE_INFO1_PPDU_TYPE_M,rate.info1)!=0) {
                    /* ath11k interprets these as the actual allocated RU tones.
                     * Do not substitute the whole channel for an OFDMA user. */
                    ru=rate.ru_end>=rate.ru_start ? rate.ru_end-rate.ru_start+1 : 0;
                    unsigned maximum=width==160 ? 1992 : width==80 ? 996 : width==40 ? 484 : 242;
                    bps=ru<=maximum ? qwzmac_he_ru_rate(ru,mcs,nss,gi_ns[gi],
                        HTT_USR_RATE_DCM(rate.rate_flags)) : 0;
                }
                if (bps && width<=negotiated_width && nss<=(unsigned)sc->num_tx_chains) {
                    sample.bps=bps; sample.phy=phy; sample.width=width;
                    sample.mcs=mcs; sample.nss=nss; sample.gi=gi_ns[gi]; sample.ru=ru;
                } else ++d->unsupported_rate;
            } else ++d->unsupported_rate;
        }
        offset+=length; remaining-=length;
    }
    if (remaining) { ++d->ppdu_malformed; return; }
    /* Publish only after the entire message has passed length validation. */
    if (sample.bps) {
        nq->tx_rate_bps=sample.bps; nq->tx_phy=sample.phy; nq->tx_width=sample.width;
        nq->tx_mcs=sample.mcs; nq->tx_nss=sample.nss; nq->tx_gi_ns=sample.gi;
        nq->tx_ru_tones=sample.ru; nq->tx_rate_time=qwzmac_nsecuptime();
        nq->tx_rate_valid=1; ni->ni_txmcs=sample.mcs;
        ++d->accepted_rates;
    }
}
