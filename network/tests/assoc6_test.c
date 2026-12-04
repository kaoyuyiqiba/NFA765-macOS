/* Test production frame builders and actual mbuf allocation, not replicas. */
#include "../adapter/internal.h"
#include "../build/test/assoc6_impl.c"
#define CHECK(c) do { ++*checks; if (!(c)) { ++*failures; qwzmac_log("FAIL ASSOC6 %d: %s\n",__LINE__,#c); } } while (0)
static struct ieee80211com assoc_ic;
static struct ieee80211_node assoc_ni;
void test_assoc6(int *checks,int *failures)
{
    struct ieee80211com *ic=&assoc_ic;struct ieee80211_node *ni=&assoc_ni;
    memset(ic,0,sizeof(*ic));memset(ni,0,sizeof(*ni));ic->ic_bss=ni;
    ic->ic_opmode=IEEE80211_M_STA;ic->ic_caps=IEEE80211_C_MFP;
    ic->ic_flags=IEEE80211_F_HTON|IEEE80211_F_HEON|IEEE80211_F_VHTON|IEEE80211_F_RSNON|IEEE80211_F_MFPR;
    ic->ic_modecaps=1<<IEEE80211_MODE_11AX;ic->ic_lintval=100;
    ic->ic_rsngroupmgmtcipher=IEEE80211_CIPHER_BIP;
    ic->ic_he_phy_cap[0]=0x1e;ic->ic_he_phy_cap[6]=0x80;
    ic->ic_he_rxmcs_160=ic->ic_he_txmcs_160=0xfffa;
    ic->ic_he_rxmcs_80=ic->ic_he_txmcs_80=0xfffa;ic->ic_he_6ghz_capa=0xc3b8;
    ni->ni_chan=&ic->ic_channels6[37];ni->ni_chan->ic_freq=6135;
    ni->ni_chan->ic_xflags=IEEE80211_CHANX_6GHZ|IEEE80211_CHANX_HE;
    ni->ni_esslen=8;memcpy(ni->ni_essid,"TestNet6",8);
    ni->ni_rsnprotos=IEEE80211_PROTO_RSN;ni->ni_rsnakms=IEEE80211_AKM_SAE;
    ni->ni_rsnciphers=ni->ni_rsngroupcipher=IEEE80211_CIPHER_CCMP;
    ni->ni_rsncaps=IEEE80211_RSNCAP_MFPC|IEEE80211_RSNCAP_MFPR;
    ni->ni_flags=IEEE80211_NODE_QOS|IEEE80211_NODE_MFP|IEEE80211_NODE_PMKID;
    memset(ni->ni_pmkid,0x5a,sizeof(ni->ni_pmkid));
    const uint8_t ofdm[]={12,18,24,36,48,72,96,108};
    ni->ni_rates.rs_nrates=sizeof(ofdm);memcpy(ni->ni_rates.rs_rates,ofdm,sizeof(ofdm));
    for (unsigned legacy=0;legacy<2;++legacy) {
        if (legacy) {
            ni->ni_rates.rs_nrates=12;memset(ni->ni_rates.rs_rates,12,12);
            ni->ni_chan=&ic->ic_channels[36];ni->ni_chan->ic_flags=IEEE80211_CHAN_A|IEEE80211_CHAN_HT;
            ni->ni_chan->ic_xflags=IEEE80211_CHANX_HE|IEEE80211_CHANX_80MHZ;
            ni->ni_rsnakms=IEEE80211_AKM_PSK;ni->ni_flags&=~IEEE80211_NODE_PMKID;
            ic->ic_flags&=~IEEE80211_F_MFPR;
        }
        for(unsigned plan=0;plan<(legacy ? 1 : 3);++plan) {
        ni->ni_he_6ghz_rx_width=plan==2 ? 160 : plan==1 ? 80 : 20;
        for(unsigned reassoc=0;reassoc<2;++reassoc) {
            struct mbuf *m=ieee80211_get_assoc_req(ic,ni,reassoc ? IEEE80211_FC0_SUBTYPE_REASSOC_REQ : IEEE80211_FC0_SUBTYPE_ASSOC_REQ);
            CHECK(m!=NULL);if(!m)continue;
            const uint8_t *p=mtod(m,const uint8_t *),*end=p+m->m_len;
            if(!legacy) CHECK(LE_READ_2(p)&IEEE80211_CAPINFO_PRIVACY);
            p+=4+(reassoc ? 6 : 0);
            unsigned count[256]={0},he=0,cap6=0;
            while(p<end) {
                CHECK(end-p>=2);if(end-p<2)break;
                unsigned id=p[0],n=p[1];CHECK(end-p>=n+2);if(end-p<n+2)break;
                ++count[id];
                if(!legacy && id==1) {CHECK(n==sizeof(ofdm));CHECK(n==sizeof(ofdm) && !memcmp(p+2,ofdm,sizeof(ofdm)));}
                if(id==48) {CHECK(n>=20);CHECK(p[19]==(legacy?2:8));
                    if(!legacy) {CHECK((LE_READ_2(p+20)&0xc0)==0xc0);CHECK(LE_READ_2(p+22)==1);CHECK(p[24]==0x5a);} }
                if(id==255 && n && p[2]==35) {++he;
                    if(!legacy) {CHECK(n==(plan==2 ? 26 : 22));CHECK((p[9]&0x3e)==(plan==2 ? 0x0c : plan==1 ? 0x04 : 0));
                    if(plan==2) {CHECK(LE_READ_2(p+24)==0xfffa);CHECK(LE_READ_2(p+26)==0xfffa);}CHECK(!(p[15]&0x80));CHECK(LE_READ_2(p+20)==0xfffa);} }
                if(id==255 && n && p[2]==59) {++cap6;CHECK(n==3);CHECK(LE_READ_2(p+3)==ic->ic_he_6ghz_capa);}
                if(id==244) CHECK(n==1 && p[2]==0x20);
                p+=n+2;
            }
            CHECK(p==end);CHECK(count[0]==1 && count[48]==1 && he==1);
            if(!legacy) {CHECK(count[1]==1 && !count[50] && !count[45] && !count[191]);CHECK(cap6==1 && count[244]==1);}
            else {CHECK(count[1]==1 && count[50]==1 && count[45]==1);CHECK(!cap6 && !count[244]);}
            m_freem(m);
        }
        }
    }
}
