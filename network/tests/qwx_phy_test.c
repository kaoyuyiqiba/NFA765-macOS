/* Production PHY and net80211 parsers; only transport/address helpers are
 * boundaries. These tests never load a kext. GPL-2.0-only. */
#include "../adapter/internal.h"
#include <qwzmac/phy.h>
/* Include production serialization to check bounds without a test copy. */
#include "../adapter/status.c"
#include "../build/test/qwx_peer_impl.c"
static struct qwx_softc phy_sc;
static struct qwx_node phy_node;
#define CHECK(c) do { ++*checks; if (!(c)) { ++*failures; \
    qwzmac_log("FAIL PHY %d: %s\n",__LINE__,#c); } } while (0)
u_int ieee80211_chan2ieee(struct ieee80211com *ic,const struct ieee80211_channel *c)
{
 uintptr_t p=(uintptr_t)c,b=(uintptr_t)ic->ic_channels6;
 if(p>=b && p<b+sizeof(ic->ic_channels6))return (p-b)/sizeof(*c);
 return (u_int)(c-ic->ic_channels);
}
u_int ieee80211_ieee2mhz(u_int chan,u_int flags)
{ return flags & IEEE80211_CHAN_2GHZ ? 2407+5*chan : 5000+5*chan; }
struct qwx_pdev *qwx_get_pdev_for_chan(struct qwx_softc *sc,struct ieee80211_channel *c)
{ (void)c; return &sc->pdevs[0]; }

static struct ieee80211_node *reset_phy(void)
{
    memset(&phy_sc,0,sizeof(phy_sc)); memset(&phy_node,0,sizeof(phy_node));
    struct ieee80211com *ic=&phy_sc.sc_ic;
    struct ath11k_pdev_cap *cap=&phy_sc.pdevs[0].cap;
    phy_sc.num_radios=1; phy_sc.num_tx_chains=phy_sc.num_rx_chains=2;
    phy_sc.pdevs[0].sc=&phy_sc;
    cap->supported_bands=WMI_HOST_WLAN_2G_CAP|WMI_HOST_WLAN_5G_CAP;
    cap->tx_chain_mask=cap->rx_chain_mask=3;
    cap->vht_cap=IEEE80211_VHTCAP_SGI80|IEEE80211_VHTCAP_SGI160|
        (IEEE80211_VHTCAP_CHAN_WIDTH_160<<IEEE80211_VHTCAP_CHAN_WIDTH_SHIFT)|
        IEEE80211_VHTCAP_SU_BEAMFORMEE;
    ((uint8_t *)cap->band[1].he_cap_phy_info)[0]=0x0c;
    ((uint8_t *)cap->band[0].he_cap_phy_info)[0]=0x02;
    setbit(phy_sc.wmi.svc_map,WMI_TLV_SERVICE_11AC);
    setbit(phy_sc.wmi.svc_map,WMI_TLV_SERVICE_11AX);
    ic->ic_softc=&phy_sc; ic->ic_state=IEEE80211_S_RUN;
    ic->ic_htcaps=IEEE80211_HTCAP_CBW20_40;
    ic->ic_flags=IEEE80211_F_HTON|IEEE80211_F_VHTON|IEEE80211_F_HEON;
    for (unsigned ch=36;ch<=64;ch+=4) {
        ic->ic_channels[ch].ic_freq=5000+5*ch;
        ic->ic_channels[ch].ic_flags=IEEE80211_CHAN_A|IEEE80211_CHAN_HT|IEEE80211_CHAN_40MHZ;
        ic->ic_channels[ch].ic_xflags=IEEE80211_CHANX_80MHZ|IEEE80211_CHANX_160MHZ;
    }
    ic->ic_channels[1].ic_freq=2412;
    ic->ic_channels[1].ic_flags=IEEE80211_CHAN_2GHZ|IEEE80211_CHAN_HT|IEEE80211_CHAN_40MHZ;
    ic->ic_channels[5]=ic->ic_channels[1]; ic->ic_channels[5].ic_freq=2432;
    qwx_phy_setup_caps(&phy_sc);
    struct ieee80211_node *ni=&phy_node.ni;
    ni->ni_ic=ic; ni->ni_chan=&ic->ic_channels[36]; ic->ic_bss=ni;
    ni->ni_flags=IEEE80211_NODE_HTCAP|IEEE80211_NODE_VHTCAP|IEEE80211_NODE_HECAP|
        IEEE80211_NODE_HT|IEEE80211_NODE_VHT|IEEE80211_NODE_HE;
    ni->ni_htcaps=IEEE80211_HTCAP_CBW20_40;
    ni->ni_htop0=IEEE80211_HTOP0_CHW|IEEE80211_HTOP0_SCO_SCA;
    ni->ni_rxmcs[0]=ni->ni_rxmcs[1]=0xff;
    ni->ni_vhtcaps=cap->vht_cap;
    ni->ni_vht_chan_width=IEEE80211_VHTOP0_CHAN_WIDTH_160;
    ni->ni_vht_chan_center_freq_idx0=50;
    ni->ni_vht_rxmcs=ni->ni_vht_txmcs=0xfffa;
    ni->ni_he_phy_cap[0]=0x0e;
    ni->ni_he_rxmcs_80=ni->ni_he_txmcs_80=0xfffa;
    ni->ni_he_rxmcs_160=ni->ni_he_txmcs_160=0xfffa;
    phy_node.peer_id=41;
    return ni;
}

static void ppdu(unsigned nss,unsigned width,unsigned mcs,unsigned gi,
    unsigned peer,int malformed)
{
    uint8_t buffer[16+4+sizeof(struct htt_ppdu_stats_user_rate)+4]={0};
    unsigned bytes=sizeof(buffer)-(malformed==9 ? 0 : 4);
    struct ath11k_htt_ppdu_stats_msg *msg=(void *)buffer;
    msg->info=FIELD_PREP(HTT_T2H_PPDU_STATS_INFO_PAYLOAD_SIZE,bytes-16);
    uint32_t tlv=FIELD_PREP(HTT_TLV_TAG,HTT_PPDU_STATS_TAG_USR_RATE)|
        FIELD_PREP(HTT_TLV_LEN,sizeof(struct htt_ppdu_stats_user_rate));
    memcpy(buffer+16,&tlv,4);
    struct htt_ppdu_stats_user_rate *rate=(void *)(buffer+20);
    rate->sw_peer_id=peer;
    rate->rate_flags=FIELD_PREP(HTT_PPDU_STATS_USER_RATE_FLAGS_PREAMBLE_M,WMI_RATE_PREAMBLE_HE)|
        FIELD_PREP(HTT_PPDU_STATS_USER_RATE_FLAGS_BW_M,width)|
        FIELD_PREP(HTT_PPDU_STATS_USER_RATE_FLAGS_NSS_M,nss-1)|
        FIELD_PREP(HTT_PPDU_STATS_USER_RATE_FLAGS_MCS_M,mcs)|
        FIELD_PREP(HTT_PPDU_STATS_USER_RATE_FLAGS_GI_M,gi);
    if (malformed==1) msg->info|=0xff000000;
    if (malformed==2) buffer[18]=0xff;
    if (malformed==3) rate->info1=FIELD_PREP(HTT_PPDU_STATS_USER_RATE_INFO1_PPDU_TYPE_M,2);
    if (malformed==5) msg->info|=FIELD_PREP(HTT_T2H_PPDU_STATS_INFO_PDEV_ID,2);
    if (malformed==6 || malformed==7) {
        rate->info1=FIELD_PREP(HTT_PPDU_STATS_USER_RATE_INFO1_PPDU_TYPE_M,2);
        rate->ru_end=malformed==6 ? 483 : 1991;
    }
    if (malformed==8) rate->rate_flags=
        FIELD_PREP(HTT_PPDU_STATS_USER_RATE_FLAGS_BW_M,2)|
        FIELD_PREP(HTT_PPDU_STATS_USER_RATE_FLAGS_MCS_M,4); /* Actual OFDM54. */
    if (malformed==9) {
        tlv=FIELD_PREP(HTT_TLV_LEN,20);
        memcpy(buffer+bytes-4,&tlv,4);
    }
    struct mbuf *m=m_gethdr(M_DONTWAIT,MT_DATA);
    m->m_len=m->m_pkthdr.len=bytes;
    memcpy(mtod(m,void *),buffer,bytes);
    if (malformed==4) {
        struct mbuf *tail=m_get(M_DONTWAIT,MT_DATA);
        m->m_len=11; tail->m_len=bytes-11;
        memcpy(mtod(tail,void *),buffer+11,tail->m_len); m->m_next=tail;
    }
    qwx_phy_ppdu(&phy_sc,m);
    m_freem(m);
}

void test_qwx_phy(int *checks,int *failures)
{
    CHECK(qwzmac_mcs_map(2,2)==0xfffa);
    CHECK(qwzmac_mcs_map(0,2)==0xffff);
    CHECK(qwzmac_mcs_map(100,2)==0xaaaa);
    CHECK(qwzmac_mcs_intersect(0xfffa,0xfff5)==0xfff5);
    CHECK(qwzmac_mcs_nss(0xfffb)==0);
    CHECK(qwzmac_mcs_nss(0xfffa)==2);
    CHECK(qwzmac_phy_rate(3,40,15,2,400,0)==300000000);
    CHECK(qwzmac_phy_rate(4,80,9,2,400,0)==866666666);
    CHECK(qwzmac_phy_rate(5,160,11,2,800,0)==2401960784ULL);
    CHECK(qwzmac_phy_rate(5,80,11,2,800,0)==1200980392ULL);
    CHECK(qwzmac_phy_rate(5,160,11,2,1600,0)<2401960784ULL);
    CHECK(qwzmac_phy_rate(5,160,11,2,3200,0)<qwzmac_phy_rate(5,160,11,2,1600,0));
    CHECK(qwzmac_phy_rate(5,160,11,2,400,0)==0);
    CHECK(qwzmac_phy_rate(5,160,12,2,800,0)==0);
    CHECK(qwzmac_phy_rate(4,20,9,2,400,0)==0);
    /* Each integer result truncates independently by at most one bit/s. */
    CHECK(qwzmac_phy_rate(5,20,4,1,800,1)==qwzmac_phy_rate(5,20,4,1,800,0)/2);
    CHECK(qwzmac_phy_rate(5,20,11,1,800,1)==0);
    CHECK(qwzmac_phy_rate(3,80,15,2,400,0)==0);
    CHECK(qwzmac_center_valid(36,50,160)); CHECK(qwzmac_center_valid(64,50,160));
    CHECK(!qwzmac_center_valid(36,58,80)); CHECK(!qwzmac_center_valid(36,49,160));

    struct ieee80211_node *ni=reset_phy();
    struct ieee80211com *ic=&phy_sc.sc_ic;
    struct wmi_channel_arg ch;
    struct peer_assoc_params peer={0};
    CHECK(ic->ic_he_txmcs_160==0xfffa);
    CHECK(!(ic->ic_vhtcaps & IEEE80211_VHTCAP_SU_BEAMFORMEE));
    CHECK(!(ic->ic_he_phy_cap[6]&0x80));
    CHECK((ic->ic_he_phy_cap[9]&0xc0)==0x80);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160);
    CHECK(ch.mode==MODE_11AX_HE160 && ch.band_center_freq1==5250);
    qwx_peer_assoc_h_vht(&phy_sc,&phy_sc.sc_vif,ni,&peer);
    qwx_peer_assoc_h_he(&phy_sc,&phy_sc.sc_vif,ni,&peer);
    CHECK(peer.he_flag && peer.vht_flag && peer.bw_160);
    CHECK(peer.peer_nss==2 && peer.peer_he_mcs_count==2);
    CHECK(peer.peer_he_rx_mcs_set[1]==0xfffa && peer.peer_he_tx_mcs_set[1]==0xfffa);
    CHECK(peer.peer_bw_rxnss_override==(BIT(31)|1));
    CHECK(peer.tx_mcs_set==(BIT(24)|0xfffa));
    /* AP uses revised VHT signaling: primary-80 center42, full-160 center50. */
    uint8_t operation[]={1,42,50,0xff,0xff};
    CHECK(ieee80211_setup_vhtop(ni,operation,sizeof(operation),1));
    CHECK(ni->ni_vht_raw_valid && ni->ni_vht_raw_op[2]==50);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160 && ch.band_center_freq1==5250);
    /* Regulatory holes, malformed centers, and missing peer 160 maps. */
    ic->ic_channels[64].ic_xflags&=~IEEE80211_CHANX_160MHZ;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80 && ch.band_center_freq1==5210);
    ni->ni_vht_raw_op[1]=43; ni->ni_vht_raw_op[2]=0;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==40);
    ni=reset_phy(); ni->ni_he_rxmcs_160=0xffff;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    ni=reset_phy(); ni->ni_flags&=~IEEE80211_NODE_HE;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160 && ch.mode==MODE_11AC_VHT160);
    ni->ni_vhtcaps&=~IEEE80211_VHTCAP_CHAN_WIDTH_MASK;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80 && ch.mode==MODE_11AC_VHT80);
    ni->ni_flags&=~IEEE80211_NODE_VHT;
    ic->ic_state=IEEE80211_S_ASSOC; /* AP refused VHT/HE; scanned caps remain. */
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==40 && ch.mode==MODE_11NA_HT40);
    ic->ic_state=IEEE80211_S_AUTH;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160 && ch.mode==MODE_11AX_HE160);
    ni=reset_phy(); ni->ni_flags=IEEE80211_NODE_ERP; ic->ic_state=IEEE80211_S_RUN;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==20 && ch.mode==MODE_11A);
    ni=reset_phy(); ni->ni_chan=&ic->ic_channels[1];
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==40 && ch.mode==MODE_11AX_HE40_2G);
    ic->ic_channels[5].ic_flags=0;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==20 && ch.mode==MODE_11AX_HE20_2G);
    /* Firmware NSS ratio: don't halve the already-limited HE160 map twice. */
    ni=reset_phy(); phy_sc.pdevs[0].cap.nss_ratio_enabled=1;
    phy_sc.pdevs[0].cap.nss_ratio_info=WMI_NSS_RATIO_1BY2_NSS;
    qwx_phy_setup_caps(&phy_sc); memset(&peer,0,sizeof(peer));
    qwx_peer_assoc_h_vht(&phy_sc,&phy_sc.sc_vif,ni,&peer);
    qwx_peer_assoc_h_he(&phy_sc,&phy_sc.sc_vif,ni,&peer);
    CHECK(ic->ic_he_txmcs_160==0xfffe && peer.peer_nss==1);
    CHECK(peer.peer_bw_rxnss_override==BIT(31));
    ni->ni_he_rxmcs_80=ni->ni_he_rxmcs_160=0xfffe;
    memset(&peer,0,sizeof(peer));
    qwx_peer_assoc_h_he(&phy_sc,&phy_sc.sc_vif,ni,&peer);
    CHECK(peer.peer_nss==1 && peer.peer_bw_rxnss_override==BIT(31));
    phy_sc.pdevs[0].cap.nss_ratio_info=WMI_NSS_RATIO_3BY4_NSS;
    qwx_phy_setup_caps(&phy_sc);
    CHECK(!(ic->ic_he_phy_cap[0]&IEEE80211_HE_PHYCAP0_CHAN_WIDTH_160_IN_5G));
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    ni=reset_phy(); clrbit(phy_sc.wmi.svc_map,WMI_TLV_SERVICE_11AX);
    qwx_phy_setup_caps(&phy_sc);
    CHECK(!IEEE80211_CHAN_HE(ni->ni_chan) && ic->ic_he_txmcs_80==0xffff);

    /* PPE length and cross-byte values come from the actual node parser. */
    ni=reset_phy(); uint8_t caps[64]={0};
    caps[6]=0x08; caps[12]=0x80;
    /* Bit 7 of the first PPE byte is already payload, not header. */
    memset(caps+17,0xfa,8); caps[25]=0xf9; memset(caps+26,0xff,6);
    ieee80211_setup_hecaps(ni,caps,31);
    CHECK(!(ni->ni_flags&IEEE80211_NODE_HECAP));
    ieee80211_setup_hecaps(ni,caps,32);
    CHECK((ni->ni_flags&IEEE80211_NODE_HECAP) && ni->ni_he_ppe_len==7);
    uint32_t nss,ru,values[8];
    CHECK(qwzmac_ppe_decode(ni->ni_he_ppe,7,&nss,&ru,values)==7);
    CHECK(nss==1 && ru==15 && values[0]==0xffffff && values[1]==0xffffff);
    CHECK(!qwzmac_ppe_decode(ni->ni_he_ppe,6,&nss,&ru,values));
    uint8_t maxppe[25]; memset(maxppe,0xff,sizeof(maxppe)); maxppe[0]=0x7f;
    CHECK(qwzmac_ppe_decode(maxppe,sizeof(maxppe),&nss,&ru,values)==25);
    CHECK(nss==7 && values[7]==0xffffff);

    /* HE operation optional fields must be present in their entirety. */
    uint8_t heop[15]={0,0xc0,2,7,0xfa,0xff,1,42,50,0,0,0,0,0,0};
    for (unsigned size=6;size<15;++size)
        CHECK(!ieee80211_setup_heop(ni,heop,size,1));
    CHECK(ieee80211_setup_heop(ni,heop,15,1));
    CHECK(ni->ni_vht_raw_op[2]==50 && ni->ni_he_basic_mcs==0xfffa);
    struct ieee80211_node active={0}; active.ni_flags=IEEE80211_NODE_HE;
    CHECK(ieee80211_sync_phyop(&active,ni,1,1));
    CHECK(active.ni_vht_raw_op[2]==50 && active.ni_he_oper_params[3]==7);
    CHECK(!ieee80211_sync_phyop(&active,ni,1,1));
    ni->ni_vht_raw_op[2]=0;
    CHECK(ieee80211_sync_phyop(&active,ni,1,0));
    ni->ni_vht_raw_op[2]=50;
    CHECK(ieee80211_sync_phyop(&active,ni,0,1));
    ni->ni_vht_raw_valid=0;
    CHECK(!ieee80211_sync_phyop(&active,ni,1,1));
    CHECK(active.ni_vht_raw_op[2]==50);
    ni->ni_vht_raw_valid=1;
    /* Rebuilt scan IEs: every buffer size, max PPE, and optional flags
     * removed from the fixed HE operation. Neither write past end nor
     * advertise optional payload which has not been serialized. */
    memcpy(ni->ni_he_ppe,maxppe,25); ni->ni_he_ppe_len=25;
    uint8_t ies[514];
    for (unsigned size=0;size<=512;++size) {
        memset(ies,0xa5,sizeof(ies)); uint8_t *end=ies;
        qwzmac_add_phy_ies(ni,36,&end,ies+size);
        int valid=end>=ies && end<=ies+size && ies[size]==0xa5;
        for (uint8_t *ie=ies;valid && ie<end;ie+=2+ie[1]) {
            if (end-ie<2 || ie[1]>end-ie-2) { valid=0; break; }
            if (ie[0]==IEEE80211_ELEMID_EXTENSION && ie[1] &&
                ie[2]==IEEE80211_ELEMID_EXT_HEOP)
                valid=ie[1]==7 && !(ie[4]&0xc0) && !(ie[5]&2);
        }
        CHECK(valid);
    }
    ieee80211_clear_hecaps(ni); ieee80211_clear_vhtcaps(ni);
    CHECK(!ni->ni_he_ppe_len && !ni->ni_vht_raw_valid);

    /* Real PPDU samples, bad lengths/peers, and unsupported HE MU frames. */
    ni=reset_phy();
    ppdu(2,5,11,0,41,0);
    CHECK(phy_node.tx_rate_valid && phy_node.tx_rate_bps==2401960784ULL);
    CHECK(phy_node.tx_nss==2 && phy_node.tx_width==160 && phy_node.tx_gi_ns==800);
    phy_node.tx_rate_valid=0; ppdu(2,5,11,0,42,0); CHECK(!phy_node.tx_rate_valid);
    ppdu(2,5,11,0,41,1); CHECK(!phy_node.tx_rate_valid);
    ppdu(2,5,11,0,41,2); CHECK(!phy_node.tx_rate_valid);
    ppdu(2,5,11,0,41,3); CHECK(!phy_node.tx_rate_valid);
    ppdu(3,5,11,0,41,0); CHECK(!phy_node.tx_rate_valid);
    ppdu(2,5,12,0,41,0); CHECK(!phy_node.tx_rate_valid);
    ppdu(2,5,11,1,41,0); CHECK(!phy_node.tx_rate_valid);
    ppdu(1,4,9,2,41,0);
    CHECK(phy_node.tx_rate_valid && phy_node.tx_gi_ns==1600 && phy_node.tx_width==80);
    phy_node.tx_rate_valid=0; ppdu(2,5,11,0,41,4);
    CHECK(phy_node.tx_rate_valid && phy_node.tx_rate_bps==2401960784ULL);
    phy_node.tx_rate_valid=0; ppdu(2,5,11,0,41,5);
    CHECK(!phy_node.tx_rate_valid);
    phy_sc.hw_params.single_pdev_only=true; ppdu(2,5,11,0,41,5);
    CHECK(phy_node.tx_rate_valid);

    /* WCN6855 reports may describe an OFDMA allocation, not the full channel.
     * Only known tone counts are used; incomplete/malformed messages never
     * overwrite the last valid measurement. Legacy fallback is measured too. */
    CHECK(qwzmac_he_ru_rate(1992,11,2,800,0)==2401960784ULL);
    CHECK(qwzmac_he_ru_rate(26,11,2,800,0)==29411764);
    CHECK(!qwzmac_he_ru_rate(33,11,2,800,0));
    CHECK(!qwzmac_he_ru_rate(26,11,2,400,0));
    CHECK(!qwzmac_he_ru_rate(26,11,2,800,1));
    CHECK(qwzmac_legacy_rate(0,4)==54000000);
    CHECK(qwzmac_legacy_rate(0,3)==6000000);
    CHECK(qwzmac_legacy_rate(1,1)==5500000);
    CHECK(qwzmac_legacy_rate(1,5)==5500000);
    CHECK(!qwzmac_legacy_rate(1,7) && !qwzmac_legacy_rate(2,0));
    ni=reset_phy(); ppdu(2,5,11,0,41,6);
    CHECK(phy_node.tx_rate_valid && phy_node.tx_ru_tones==484);
    CHECK(phy_node.tx_rate_bps==573529411);
    ppdu(2,5,11,0,41,7);
    CHECK(phy_node.tx_rate_bps==2401960784ULL && phy_node.tx_ru_tones==1992);
    ppdu(1,2,0,0,41,8);
    CHECK(phy_node.tx_rate_bps==54000000 && phy_node.tx_phy==0 && !phy_node.tx_gi_ns);
    phy_node.tx_rate_valid=0; ppdu(2,5,11,0,41,9);
    CHECK(!phy_node.tx_rate_valid && phy_sc.phy_diag.ppdu_malformed==1);
    CHECK(phy_sc.phy_diag.ppdu_messages==4 && phy_sc.phy_diag.accepted_rates==3);

    /* Adjacent FCC rules are allowed to form 160 MHz, but every subchannel
     * and explicit ban must still pass. This regresses the previous false
     * 80 MHz ceiling without inventing a wider regulatory rule. */
    ni=reset_phy();
    struct cur_reg_rule rules[3]={
        {.start_freq=5170,.end_freq=5250,.max_bw=80},
        {.start_freq=5250,.end_freq=5330,.max_bw=80}};
    struct cur_regulatory_info reg={.max_bw_5ghz=160,.num_5ghz_reg_rules=2,
        .reg_rules_5ghz_ptr=rules};
    for (unsigned c=36;c<=64;c+=4) ic->ic_channels[c].ic_xflags&=~IEEE80211_CHANX_160MHZ;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160);
    rules[1].start_freq=5251; qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    rules[1].start_freq=5250; rules[1].flags=REGULATORY_CHAN_NO_160MHZ;
    qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    rules[1].flags=0; reg.max_bw_5ghz=80; qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    reg.max_bw_5ghz=0; qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    reg.max_bw_5ghz=160;
    struct cur_reg_rule swap=rules[0]; rules[0]=rules[1]; rules[1]=swap;
    qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160);
    rules[2]=(struct cur_reg_rule){.start_freq=5170,.end_freq=5330,.max_bw=160,
        .flags=REGULATORY_CHAN_RADAR}; reg.num_5ghz_reg_rules=3;
    qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(ic->ic_channels[36].ic_flags & IEEE80211_CHAN_PASSIVE);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160);
    rules[2]=(struct cur_reg_rule){.start_freq=5170,.end_freq=5330,.max_bw=160,
        .flags=REGULATORY_CHAN_NO_80MHZ}; reg.num_5ghz_reg_rules=3;
    qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==40);
    rules[2].flags=REGULATORY_CHAN_NO_HT40; qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==20);
    rules[2].flags=REGULATORY_CHAN_DISABLED; qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==0);

    /* A scan/beacon upgrade must not reset a valid narrower association.
     * A true shrink is confirmed over time, once, outside scanning. */
    ni=reset_phy(); struct qwx_vif *v=&phy_sc.sc_vif;
    v->is_up=1; v->started_width=80; v->started_center_freq=5210;
    v->started_phymode=MODE_11AX_HE80;
    CHECK(qwx_phy_channel_advertised(&phy_sc,ni,&ch)==160);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80 && ch.band_center_freq1==5210);
    for (unsigned n=0;n<5;++n) CHECK(!qwx_phy_width_change(&phy_sc,ni,1000000000ULL+n*100000000ULL));
    CHECK(!v->width_recovery_queued && phy_sc.phy_diag.width_upgrades_held==5);
    v->started_width=160; v->started_center_freq=5250;
    ni->ni_vht_chan_width=IEEE80211_VHTOP0_CHAN_WIDTH_80;
    ni->ni_vht_chan_center_freq_idx0=42;
    CHECK(!qwx_phy_width_change(&phy_sc,ni,2000000000ULL));
    CHECK(!qwx_phy_width_change(&phy_sc,ni,2100000000ULL));
    CHECK(!qwx_phy_width_change(&phy_sc,ni,2200000000ULL));
    CHECK(qwx_phy_width_change(&phy_sc,ni,2500000000ULL));
    CHECK(!qwx_phy_width_change(&phy_sc,ni,2600000000ULL));
    CHECK(phy_sc.phy_diag.width_recoveries==1);
    v->width_recovery_queued=0; phy_sc.scan.state=ATH11K_SCAN_RUNNING;
    CHECK(!qwx_phy_width_change(&phy_sc,ni,3000000000ULL) && !v->width_pending_count);
    phy_sc.scan.state=ATH11K_SCAN_IDLE; ic->ic_flags|=IEEE80211_F_BGSCAN;
    CHECK(!qwx_phy_width_change(&phy_sc,ni,4000000000ULL));
    ic->ic_flags&=~IEEE80211_F_BGSCAN;
    CHECK(!qwx_phy_width_change(&phy_sc,ni,5000000000ULL));
    CHECK(!qwx_phy_width_change(&phy_sc,ni,5600000000ULL));
    CHECK(qwx_phy_width_change(&phy_sc,ni,5700000000ULL));
    struct qwzmac_dev device={.attached=1,.dev=(void *)&phy_sc};
    struct qwzmac_phy_diagnostics diagnostics;
    CHECK(!qwzmac_qwz_phy_diagnostics(&device,&diagnostics));
    CHECK(diagnostics.version==QWZMAC_PHY_DIAG_VERSION && diagnostics.size==sizeof(diagnostics));
    CHECK(diagnostics.active_width==160 && diagnostics.advertised_width==80);
    CHECK(diagnostics.width_recoveries==2 && diagnostics.state==IEEE80211_S_RUN);
    /* Before association response only scan capabilities exist. The firmware
     * peer mode must agree with its actual HT/VHT/HE flags and rate tables,
     * independently of the wider VDEV receive channel needed for the AP. */
    ni=reset_phy(); ic->ic_state=IEEE80211_S_AUTH;
    ni->ni_flags &= ~(IEEE80211_NODE_HT|IEEE80211_NODE_VHT|IEEE80211_NODE_HE);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160 && ch.mode==MODE_11AX_HE160);
    qwx_peer_assoc_prepare(&phy_sc,&phy_sc.sc_vif,ni,&peer,0);
    CHECK(peer.peer_phymode==MODE_11A);
    CHECK(!peer.ht_flag && !peer.vht_flag && !peer.he_flag && !peer.bw_160 && !peer.bw_80);
    CHECK(peer.peer_nss==1 && !peer.peer_he_mcs_count && !peer.peer_bw_rxnss_override);
    /* After response, all negotiated capability/rate fields must travel with
     * HE160. Also cover the AP declining HE or all HT-family modes. */
    ic->ic_state=IEEE80211_S_ASSOC;
    ni->ni_flags |= IEEE80211_NODE_HT|IEEE80211_NODE_VHT|IEEE80211_NODE_HE|IEEE80211_NODE_QOS;
    qwx_peer_assoc_prepare(&phy_sc,&phy_sc.sc_vif,ni,&peer,1);
    struct wmi_peer_assoc_complete_cmd wire={0};
    qwx_wmi_copy_peer_flags(&wire,&peer,0);
    CHECK(peer.peer_phymode==MODE_11AX_HE160 && peer.he_flag && peer.bw_160);
    CHECK(peer.peer_he_mcs_count==2 && peer.peer_nss==2);
    CHECK((wire.peer_flags & (WMI_PEER_HE|WMI_PEER_160MHZ|WMI_PEER_HT))==
        (WMI_PEER_HE|WMI_PEER_160MHZ|WMI_PEER_HT));
    ni->ni_flags &= ~IEEE80211_NODE_HE;
    qwx_peer_assoc_prepare(&phy_sc,&phy_sc.sc_vif,ni,&peer,1);
    CHECK(peer.peer_phymode==MODE_11AC_VHT160 && !peer.he_flag && peer.vht_flag);
    ni->ni_flags &= ~(IEEE80211_NODE_HT|IEEE80211_NODE_VHT);
    qwx_peer_assoc_prepare(&phy_sc,&phy_sc.sc_vif,ni,&peer,1);
    CHECK(peer.peer_phymode==MODE_11A && !peer.ht_flag && !peer.vht_flag && !peer.he_flag);
    ni=reset_phy(); ic->ic_state=IEEE80211_S_ASSOC;
    phy_sc.sc_vif.started_width=160;
    qwx_phy_association_failed(&phy_sc,ni);
    CHECK(phy_sc.phy_diag.assoc_fallbacks==1 && phy_sc.phy_retry_width==80);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80 && ch.band_center_freq1==5210);
    CHECK(qwx_phy_channel_advertised(&phy_sc,ni,&ch)==160);
    qwx_peer_assoc_prepare(&phy_sc,&phy_sc.sc_vif,ni,&peer,1);
    CHECK(peer.peer_phymode==MODE_11AX_HE80 && peer.bw_80 && !peer.bw_160);
    CHECK(peer.he_flag && peer.peer_he_mcs_count==1 && !peer.peer_bw_rxnss_override);
    qwx_phy_association_failed(&phy_sc,ni);
    CHECK(phy_sc.phy_diag.assoc_fallbacks==1);
    ni->ni_macaddr[5]=1;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160);
    phy_sc.sc_vif.started_width=80;
    qwx_phy_association_failed(&phy_sc,ni);
    CHECK(phy_sc.phy_diag.assoc_fallbacks==1);
    ni=reset_phy();
    rules[0]=(struct cur_reg_rule){.start_freq=5170,.end_freq=5170,.max_bw=160};
    reg.num_5ghz_reg_rules=1;
    qwx_phy_reg_channels(&phy_sc,&reg);
    CHECK(!(ic->ic_channels[36].ic_xflags & (IEEE80211_CHANX_80MHZ|IEEE80211_CHANX_160MHZ)));
    /* An HE-only 6 GHz peer must not require fake HT/VHT or inherit the
     * AP's 320 MHz center. Verify real peer-command flags and limits. */
    ni=reset_phy();ic->ic_state=IEEE80211_S_AUTH;
    ni->ni_chan=&ic->ic_channels6[37];ni->ni_chan->ic_freq=6135;
    ni->ni_chan->ic_flags=IEEE80211_CHAN_OFDM;
    ni->ni_chan->ic_xflags=IEEE80211_CHANX_6GHZ|IEEE80211_CHANX_HE;
    ni->ni_flags=IEEE80211_NODE_HECAP|IEEE80211_NODE_HE|IEEE80211_NODE_QOS|IEEE80211_NODE_MFP;
    ni->ni_he_6ghz_op_valid=1;ni->ni_he_6ghz_op[0]=37;
    ni->ni_he_6ghz_op[1]=3;ni->ni_he_6ghz_op[2]=39;ni->ni_he_6ghz_op[3]=47;
    ni->ni_he_6ghz_capa=(3<<9)|(2<<6)|(7<<3)|3;
    ni->ni_he_mac_cap[3]=1<<3;
    qwzmac_6_add_rule(&phy_sc.sixghz,5925,7125,160,0,17,0);
    CHECK(!qwx_phy_channel(&phy_sc,ni,&ch));
    qwzmac_6_tx_add(&phy_sc.sixghz,0,5925,7125,160,0,17,0,1,-5);
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160 && ch.freq==6135 && ch.band_center_freq1==6185);
    CHECK(ch.mode==MODE_11AX_HE160 && ch.allow_he && !ch.allow_ht && !ch.allow_vht);
    qwx_peer_assoc_prepare(&phy_sc,&phy_sc.sc_vif,ni,&peer,0);
    CHECK(peer.peer_phymode==MODE_11AX_HE160 && peer.he_flag && !peer.ht_flag && !peer.vht_flag);
    CHECK(!peer.bw_40 && !peer.bw_80 && peer.bw_160 && peer.peer_he_mcs_count==2 && peer.peer_nss==2);
    CHECK(peer.peer_he_caps_6ghz==ni->ni_he_6ghz_capa && peer.peer_mpdu_density==1);
    CHECK(peer.peer_max_mpdu==((1U<<21)-1) && !peer.static_mimops_flag && !peer.dynamic_mimops_flag);
    /* Width selection, real peer MCS serialization and fallback agree. */
    phy_sc.sixghz.tx_rules[0].max_bw=80;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80 && ch.band_center_freq1==6145 && ch.mode==MODE_11AX_HE80);
    qwx_peer_assoc_prepare(&phy_sc,&phy_sc.sc_vif,ni,&peer,0);
    CHECK(peer.bw_80 && !peer.bw_160 && peer.peer_he_mcs_count==1);
    phy_sc.sixghz.tx_rules[0].max_bw=160;
    ni->ni_he_rxmcs_160=0xffff;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    ni->ni_he_rxmcs_160=0xfffa;
    phy_sc.sc_vif.started_width=160;
    qwx_phy_association_failed(&phy_sc,ni);
    CHECK(phy_sc.phy_retry_width==80 && qwx_phy_channel(&phy_sc,ni,&ch)==80);
    phy_sc.phy_retry_width=0;
    phy_sc.sc_vif.started_width=80;phy_sc.sc_vif.is_up=1;ic->ic_state=IEEE80211_S_RUN;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    CHECK(qwx_phy_channel_advertised(&phy_sc,ni,&ch)==160);
    phy_sc.sc_vif.is_up=0;
    ni->ni_he_6ghz_op[3]=0; /* Linux width-code-3/CCFS1=0 compatibility. */
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80 && ch.band_center_freq1==6145);
    ni->ni_he_phy_cap[0]&=~0x04;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==20 && ch.band_center_freq1==6135);
    ni->ni_he_phy_cap[0]|=0x04;
    ni->ni_he_6ghz_op[2]=47; /* Not the primary 80 segment. */
    CHECK(!qwx_phy_channel(&phy_sc,ni,&ch));
    ni->ni_he_6ghz_op[2]=39;
    phy_sc.sixghz.tx_rules[0].max_bw=40;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==20); /* no unsolicited 40-only OM */
    phy_sc.sixghz.tx_rules[0].max_bw=160;
    ni->ni_he_6ghz_op[1]=1;ni->ni_he_6ghz_op[2]=35;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==40 && ch.band_center_freq1==6125);
    qwx_peer_assoc_prepare(&phy_sc,&phy_sc.sc_vif,ni,&peer,0);
    CHECK(peer.bw_40 && !peer.bw_80 && !peer.bw_160);
    ni->ni_he_6ghz_op[1]=3;ni->ni_he_6ghz_op[2]=39;
    ni->ni_flags&=~IEEE80211_NODE_HE;
    CHECK(!qwx_phy_peer_channel(&phy_sc,ni,&ch));
    ni->ni_flags|=IEEE80211_NODE_HE;
    /* Real profile parsing participates in width planning, not only VDEV power. */
    const uint8_t wide_bss_ies[]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,8,192,0,244,1,32,255,26,35,0,0,0,0,0,0,12,0,0,0,0,0,0,0,0,0,0,250,255,250,255,250,255,250,255,255,12,36,0,0,2,0,250,255,37,3,39,47,0,255,3,59,184,195,195,5,19,40,36,32,28};
    struct qwzmac_scan_bss *b=&phy_sc.six_join_bss;
    b->freq_mhz=6135;b->channel=37;b->capability=0x11;
    b->ie_len=sizeof(wide_bss_ies);memcpy(b->ies,wide_bss_ies,sizeof(wide_bss_ies));
    memcpy(b->bssid,ni->ni_bssid,6);ni->ni_he_6ghz_op[3]=47;
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==160);
    b->ies[b->ie_len-1]=0xfc; /* 160 MHz power below representable limit */
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80 && ch.band_center_freq1==6145);
    b->ies[b->ie_len-6]=4;b->ies[b->ie_len-5]=0x12;--b->ie_len; /* EIRP count 2 */
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==80);
    b->ies[b->ie_len-5]=3;b->ies[b->ie_len-4]=0x11;--b->ie_len; /* EIRP count 1 */
    CHECK(qwx_phy_channel(&phy_sc,ni,&ch)==20);
    phy_sc.sixghz.tx_rules[0].flags=1;
    CHECK(!qwx_phy_channel(&phy_sc,ni,&ch));
    /* Flow diagnostics must preserve cumulative counters and report live
     * queues without clearing either. Values above UINT32_MAX catch truncation. */
    struct qwzmac_flow_diagnostics flow, again;
    phy_sc.flow_diag.rx_reaped[3] = (1ULL << 33) + 7;
    phy_sc.flow_diag.tx_submitted[2] = 37;
    phy_sc.flow_diag.tx_released[2] = 31;
    phy_sc.flow_diag.rx_reo_errors[31] = 9;
    phy_sc.dp.tx_ring[2].queued = 6;
    phy_sc.sc_ic.ic_if.if_qwzmac_rx_same_seq_drops = 11;
    phy_sc.sc_ic.ic_if.if_qwzmac_rx_hw_dup_validated = (1ULL << 34) + 1;
    phy_sc.sc_ic.ic_if.if_snd.ifq_qdrops = 13;
    CHECK(!qwzmac_qwz_flow_diagnostics(&device, &flow));
    CHECK(flow.version == QWZMAC_FLOW_DIAG_VERSION && flow.size == sizeof(flow));
    CHECK(flow.rx_reaped[3] == (1ULL << 33) + 7 && flow.rx_reo_errors[31] == 9);
    CHECK(flow.tx_submitted[2] == 37 && flow.tx_released[2] == 31 && flow.tx_queued[2] == 6);
    CHECK(flow.rx_same_seq_drops == 11 && flow.rx_hw_dup_validated == (1ULL << 34) + 1);
    CHECK(flow.fifo_drops == 13 && flow.state == ic->ic_state);
    CHECK(!qwzmac_qwz_flow_diagnostics(&device, &again) && !memcmp(&flow, &again, sizeof(flow)));
    CHECK(qwzmac_qwz_flow_diagnostics(NULL, &flow) == ENXIO);
    CHECK(flow.version == 0 && flow.rx_reaped[3] == 0);
}
