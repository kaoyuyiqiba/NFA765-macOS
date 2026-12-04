/* Actual M1/M2, PMKSA, crypto, RSN encoder, mbufs and interface queue.
 * Synthetic test keys only. Compare M2 IEs with production AssocReq, as
 * hostapd wpa_auth.c does before accepting M2. */
#include "../adapter/internal.h"
#include <net80211/ieee80211_priv.h>
#include <net/if_llc.h>
struct mbuf *ieee80211_get_assoc_req(struct ieee80211com *,struct ieee80211_node *,int);
#include "../build/test/eapol_impl.c"
static struct ieee80211com eapol_ic;
static struct ieee80211_node eapol_ni;
static unsigned tx_starts;
static unsigned session_key_deletes;
void test_he_tx_session(struct ieee80211com *, struct ieee80211_node *, int *, int *);
static void session_delete_key(struct ieee80211com *ic,struct ieee80211_node *ni,
    struct ieee80211_key *key)
{
 ++session_key_deletes;ieee80211_delete_key(ic,ni,key);
}
static int session_zero(const void *p,size_t n)
{
 const uint8_t *b=p;while(n--)if(*b++)return 0;return 1;
}
static void eapol_start(struct ifnet *ifp) {(void)ifp;++tx_starts;}
static const uint8_t *find_ie(const uint8_t *p,const uint8_t *end,unsigned id)
{
 const uint8_t *found=NULL;
 while(p+2<=end) {
  if(p+2+p[1]>end)return NULL;
  if(p[0]==id) {if(found)return NULL;found=p;}
  p+=2+p[1];
 }
 return p==end?found:NULL;
}
#define CHECK(c) do {++*checks;if(!(c)){++*failures;qwzmac_log("FAIL EAPOL SAE %u: %s\n",__LINE__,#c);}}while(0)
void test_eapol_sae(int *checks,int *failures)
{
 struct ieee80211com *ic=&eapol_ic;struct ieee80211_node *ni=&eapol_ni;
 for(unsigned legacy=0;legacy<2;++legacy) {
  memset(ic,0,sizeof(*ic));memset(ni,0,sizeof(*ni));tx_starts=0;
  ic->ic_bss=ni;ic->ic_opmode=IEEE80211_M_STA;ic->ic_state=IEEE80211_S_RUN;
  ic->ic_caps=IEEE80211_C_MFP;
  ic->ic_flags=IEEE80211_F_HTON|IEEE80211_F_HEON|IEEE80211_F_RSNON|IEEE80211_F_MFPR;
  ic->ic_modecaps=1<<IEEE80211_MODE_11AX;ic->ic_lintval=100;
  ic->ic_he_rxmcs_80=ic->ic_he_txmcs_80=0xfffa;
  ic->ic_rsngroupmgmtcipher=IEEE80211_CIPHER_BIP;
  ni->ni_chan=legacy?&ic->ic_channels[36]:&ic->ic_channels6[37];
  ni->ni_chan->ic_freq=legacy?5180:6135;ni->ni_chan->ic_flags=IEEE80211_CHAN_OFDM;
  ni->ni_chan->ic_xflags=IEEE80211_CHANX_HE|(legacy?0:IEEE80211_CHANX_6GHZ);
  ni->ni_rsnprotos=IEEE80211_PROTO_RSN;
  ni->ni_rsnakms=legacy?IEEE80211_AKM_PSK:IEEE80211_AKM_SAE;
  ni->ni_rsnciphers=ni->ni_rsncipher=ni->ni_rsngroupcipher=IEEE80211_CIPHER_CCMP;
  ni->ni_rsncaps=IEEE80211_RSNCAP_MFPC|IEEE80211_RSNCAP_MFPR;
  ni->ni_flags=IEEE80211_NODE_MFP|IEEE80211_NODE_PMKID;
  ni->ni_rsn_supp_state=RSNA_SUPP_PTKSTART;
  ni->ni_rates.rs_nrates=8;const uint8_t rates[]={12,18,24,36,48,72,96,108};
  memcpy(ni->ni_rates.rs_rates,rates,8);ni->ni_esslen=4;memcpy(ni->ni_essid,"test",4);
  for(unsigned n=0;n<6;++n){ic->ic_myaddr[n]=0x20+n;ni->ni_macaddr[n]=ni->ni_bssid[n]=0x10+n;}
  uint8_t pmk[32],id[16];for(unsigned n=0;n<32;++n)pmk[n]=n;memset(id,0x5a,16);memcpy(ni->ni_pmkid,id,16);
  TAILQ_INIT(&ic->ic_pmksa);ic->ic_if.if_start=eapol_start;ifq_init(&ic->ic_if.if_snd,&ic->ic_if,0);
  if(!legacy)CHECK(ieee80211_pmksa_add_sae(ic,ni->ni_macaddr,pmk,id,0)!=NULL);
  else memcpy(ic->ic_psk,pmk,32);
  if(!legacy) {
   /* Reproduce production failure: a new AP handshake starts at 7, below
    * the previous completed association's replay counter. Old code drops
    * M1 in the exact branch observed in the hardware log (line 221). */
   struct ieee80211_eapol_key stale_m1={0};stale_m1.replaycnt[7]=7;
   ni->ni_replaycnt=42;ni->ni_replaycnt_ok=1;
   unsigned replays=ic->ic_stats.is_rx_eapol_replay;
   ieee80211_recv_4way_msg1(ic,&stale_m1,ni);
   CHECK(tx_starts==0);CHECK(ic->ic_stats.is_rx_eapol_replay==replays+1);
   ic->ic_delete_key=session_delete_key;session_key_deletes=0;
   ni->ni_flags|=IEEE80211_NODE_PMK|IEEE80211_NODE_TXRXPROT|
       IEEE80211_NODE_RXMGMTPROT|IEEE80211_NODE_TXMGMTPROT|IEEE80211_NODE_RSN_NEW_PTK;
   ni->ni_port_valid=1;ni->ni_reqreplaycnt=55;ni->ni_reqreplaycnt_ok=1;
   ni->ni_pairwise_key.k_cipher=IEEE80211_CIPHER_CCMP;
   ni->ni_pairwise_key.k_len=16;memset(ni->ni_pairwise_key.k_key,0x5a,16);
   ic->ic_nw_keys[4].k_cipher=IEEE80211_CIPHER_BIP;
   ic->ic_nw_keys[4].k_len=16;memset(ic->ic_nw_keys[4].k_key,0xa5,16);
   memset(&ni->ni_ptk,0xa5,sizeof(ni->ni_ptk));memset(ni->ni_pmk,0xa5,sizeof(ni->ni_pmk));
   ni->ni_associd=9;ni->ni_rxseq=123;
   for(unsigned t=0;t<IEEE80211_NUM_TID;++t)ni->ni_qos_rxseqs[t]=123;
   /* A rekey on a live association must retain its anti-replay state. */
   CHECK(qwx_6_reset_session(ic)==EBUSY);
   CHECK(ni->ni_replaycnt_ok==1 && ni->ni_replaycnt==42 && ni->ni_port_valid==1);
   CHECK(session_key_deletes==0);
   ic->ic_state=IEEE80211_S_SCAN;
   CHECK(qwx_6_reset_session(ic)==0);
   CHECK(ni->ni_ic==ic); /* Fresh BSS was zeroed; no node_copy took place. */
   CHECK(!ni->ni_replaycnt_ok && !ni->ni_replaycnt && !ni->ni_reqreplaycnt_ok && !ni->ni_reqreplaycnt);
   CHECK(!ni->ni_port_valid && !ni->ni_associd && ni->ni_rsn_supp_state==RSNA_SUPP_INITIALIZE);
   CHECK(!(ni->ni_flags&(IEEE80211_NODE_PMK|IEEE80211_NODE_PMKID|IEEE80211_NODE_TXRXPROT|
       IEEE80211_NODE_RXMGMTPROT|IEEE80211_NODE_TXMGMTPROT|IEEE80211_NODE_RSN_NEW_PTK)));
   CHECK(ni->ni_flags&IEEE80211_NODE_MFP);CHECK(session_key_deletes==2);
   CHECK(session_zero(&ni->ni_pairwise_key,sizeof(ni->ni_pairwise_key)));
   CHECK(session_zero(ic->ic_nw_keys,sizeof(ic->ic_nw_keys)));
   CHECK(session_zero(&ni->ni_ptk,sizeof(ni->ni_ptk)) && session_zero(ni->ni_pmk,sizeof(ni->ni_pmk)));
   CHECK(session_zero(ni->ni_pmkid,sizeof(ni->ni_pmkid)) && session_zero(ni->ni_nonce,sizeof(ni->ni_nonce)));
   CHECK(ni->ni_rxseq==0xffffU);
   for(unsigned t=0;t<IEEE80211_NUM_TID;++t)CHECK(ni->ni_qos_rxseqs[t]==0xffffU);
   CHECK(ieee80211_pmksa_find(ic,ni,id)!=NULL);
   // The verified SAE broker binds the new PMKID; RUN then expects M1.
   memcpy(ni->ni_pmkid,id,sizeof(id));ni->ni_flags|=IEEE80211_NODE_PMKID;
   ic->ic_state=IEEE80211_S_RUN;ni->ni_rsn_supp_state=RSNA_SUPP_PTKSTART;
  }
  struct mbuf *assoc=ieee80211_get_assoc_req(ic,ni,IEEE80211_FC0_SUBTYPE_ASSOC_REQ);
  CHECK(assoc!=NULL);if(!assoc)continue;
  const uint8_t *a=mtod(assoc,const uint8_t *)+4,*end=mtod(assoc,const uint8_t *)+assoc->m_len;
  const uint8_t *arsn=find_ie(a,end,48),*arx=find_ie(a,end,244);CHECK(arsn!=NULL);CHECK((arx!=NULL)==!legacy);
  struct ieee80211_eapol_key m1={0};m1.paylen[1]=0;m1.replaycnt[7]=7;
  for(unsigned n=0;n<32;++n)m1.nonce[n]=0xa0+n;
  ieee80211_recv_4way_msg1(ic,&m1,ni);
  CHECK(tx_starts==1);CHECK(ni->ni_rsn_supp_state==RSNA_SUPP_PTKNEGOTIATING);
  CHECK((ni->ni_flags&(IEEE80211_NODE_PMK|IEEE80211_NODE_RSN_NEW_PTK))==(IEEE80211_NODE_PMK|IEEE80211_NODE_RSN_NEW_PTK));
  struct mbuf *m2=ifq_dequeue(&ic->ic_if.if_snd);CHECK(m2!=NULL);
  if(m2) {
   CHECK(m2->m_len>=14+sizeof(struct ieee80211_eapol_key));
   const struct ether_header *eh=mtod(m2,const struct ether_header *);
   CHECK(eh->ether_type==htons(ETHERTYPE_EAPOL));CHECK(!memcmp(eh->ether_shost,ic->ic_myaddr,6));CHECK(!memcmp(eh->ether_dhost,ni->ni_macaddr,6));
   struct ieee80211_eapol_key *k=(void *)(eh+1);unsigned info=BE_READ_2(k->info),pay=BE_READ_2(k->paylen);
   CHECK(k->desc==EAPOL_KEY_DESC_IEEE80211);CHECK((info&EAPOL_KEY_VERSION_MASK)==(legacy?2:0));
   CHECK((info&(EAPOL_KEY_PAIRWISE|EAPOL_KEY_KEYMIC))==(EAPOL_KEY_PAIRWISE|EAPOL_KEY_KEYMIC));
   CHECK(BE_READ_2(k->len)+4==m2->m_len-14);CHECK(pay==m2->m_len-14-sizeof(*k));
   CHECK(!memcmp(k->replaycnt,m1.replaycnt,8));CHECK(!memcmp(k->nonce,ic->ic_nonce,32));
   const uint8_t *data=(const void *)(k+1),*last=data+pay;
   const uint8_t *rsn=find_ie(data,last,48),*rx=find_ie(data,last,244);
   CHECK(rsn && arsn && rsn[1]==arsn[1] && !memcmp(rsn,arsn,2+arsn[1]));
   CHECK(legacy ? rx==NULL : rx && arx && rx[1]==arx[1] && !memcmp(rx,arx,2+arx[1]));
   struct ieee80211_ptk ptk={0};ieee80211_derive_ptk(ni->ni_rsnakms,pmk,ni->ni_macaddr,ic->ic_myaddr,m1.nonce,k->nonce,&ptk);
   CHECK(!ieee80211_eapol_key_check_mic(k,ptk.kck,ni->ni_rsnakms));
   m_freem(m2);
  }
  /* Actual M1/M2 retransmissions preserve the pending PTK; a new ANonce,
   * PMK or handshake start must generate a fresh SNonce. */
  uint8_t snonce[32];memcpy(snonce,ic->ic_nonce,32);
  ieee80211_recv_4way_msg1(ic,&m1,ni);
  CHECK(tx_starts==2);CHECK(!memcmp(snonce,ic->ic_nonce,32));
  struct mbuf *retry_m2=ifq_dequeue(&ic->ic_if.if_snd);CHECK(retry_m2!=NULL);
  if(retry_m2) {
   struct ieee80211_eapol_key *k=(void *)(mtod(retry_m2,struct ether_header *)+1);
   struct ieee80211_ptk ptk={0};
   ieee80211_derive_ptk(ni->ni_rsnakms,pmk,ni->ni_macaddr,ic->ic_myaddr,m1.nonce,snonce,&ptk);
   CHECK(!memcmp(k->nonce,snonce,32));
   CHECK(!ieee80211_eapol_key_check_mic(k,ptk.kck,ni->ni_rsnakms));
   m_freem(retry_m2);
  }
  m1.nonce[0]^=1;
  ieee80211_recv_4way_msg1(ic,&m1,ni);
  CHECK(memcmp(snonce,ic->ic_nonce,32));
  memcpy(snonce,ic->ic_nonce,32);ifq_purge(&ic->ic_if.if_snd);
  ni->ni_rsn_supp_state=RSNA_SUPP_PTKSTART;
  ieee80211_recv_4way_msg1(ic,&m1,ni);
  CHECK(memcmp(snonce,ic->ic_nonce,32));ifq_purge(&ic->ic_if.if_snd);
  if(legacy) {
   memcpy(snonce,ic->ic_nonce,32);ic->ic_psk[0]^=1;
   ieee80211_recv_4way_msg1(ic,&m1,ni);
   CHECK(memcmp(snonce,ic->ic_nonce,32));ifq_purge(&ic->ic_if.if_snd);
  }
  if(!legacy) {
   /* Resetting the new association must not disable replay checks once
    * that association has installed its own counter. */
   ni->ni_replaycnt=8;ni->ni_replaycnt_ok=1;
   unsigned replays=ic->ic_stats.is_rx_eapol_replay;
   ieee80211_recv_4way_msg1(ic,&m1,ni);
   CHECK(tx_starts==4);CHECK(ic->ic_stats.is_rx_eapol_replay==replays+1);
   CHECK(ifq_dequeue(&ic->ic_if.if_snd)==NULL);
   /* Continue the SAME fresh SAE BSS through actual TX BA timer dispatch,
    * not a stubbed addba_request: this is the 0.7.5 panic path. */
   test_he_tx_session(ic,ni,checks,failures);
  }
  m_freem(assoc);ifq_purge(&ic->ic_if.if_snd);
  ieee80211_node_cleanup(ic,ni);
  struct ieee80211_pmk *p;while((p=TAILQ_FIRST(&ic->ic_pmksa))) {TAILQ_REMOVE(&ic->ic_pmksa,p,pmk_next);explicit_bzero(p,sizeof(*p));free(p,M_DEVBUF,sizeof(*p));}
 }
}
