/* Production Block Ack request -> asynchronous driver start -> accept -> DELBA.
 * No radio emulation. The RX reorder queue allocation and timers are real. */
#include "../adapter/internal.h"
#include <net80211/ieee80211_priv.h>
static unsigned starts,stops,responses,status,bar_calls;
static unsigned tx_starts;
static int start_error;
void ieee80211_rx_ba_timeout(void *p){(void)p;}
void ieee80211_input_ba_gap_timeout(void *p){(void)p;}
void ieee80211_ba_move_window(struct ieee80211com *ic,struct ieee80211_node *ni,
 uint8_t tid,uint16_t ssn,struct mbuf_list *ml)
{(void)ic;(void)ni;(void)tid;(void)ssn;(void)ml;}
void ieee80211_bar_tid(struct ieee80211com *ic,struct ieee80211_node *ni,uint8_t tid,uint16_t ssn)
{(void)ic;(void)ni;(void)tid;(void)ssn;++bar_calls;}
#include "../build/test/he_ba_impl.c"
static int start_rx(struct ieee80211com *ic,struct ieee80211_node *ni,uint8_t tid)
{(void)ic;(void)ni;(void)tid;++starts;return start_error;}
static void stop_rx(struct ieee80211com *ic,struct ieee80211_node *ni,uint8_t tid)
{(void)ic;(void)ni;(void)tid;++stops;}
static int send_action(struct ieee80211com *ic,struct ieee80211_node *ni,int type,int arg,int extra)
{(void)ic;(void)ni;(void)type;(void)arg;++responses;status=(unsigned)extra>>16;return 0;}
#define CHECK(c) do{++*checks;if(!(c)){++*failures;qwzmac_log("FAIL HE BA %u: %s\n",__LINE__,#c);}}while(0)
static struct ieee80211com ba_ic;
static struct ieee80211_node ba_ni;
static int start_tx(struct ieee80211com *ic,struct ieee80211_node *ni,uint8_t tid)
{(void)ic;(void)ni;(void)tid;++tx_starts;return EBUSY;}
void test_he_tx_session(struct ieee80211com *ic,struct ieee80211_node *ni,
    int *checks,int *failures)
{
 CHECK(ni->ni_ic==ic);
 if(ni->ni_ic!=ic)return; /* An old-source run reports the missing invariant. */
 qwzmac_spl_lock();
 ni->ni_flags|=IEEE80211_NODE_HE|IEEE80211_NODE_QOS;
 ni->ni_port_valid=1;ic->ic_state=IEEE80211_S_RUN;ic->ic_if.if_flags|=IFF_RUNNING;
 ic->ic_bss=ni;ic->ic_caps|=IEEE80211_C_TX_AMPDU;
 ic->ic_send_mgmt=send_action;ic->ic_ampdu_tx_start=start_tx;
 ni->ni_qos_txseqs[0]=0x123;responses=tx_starts=0;
 CHECK(ieee80211_can_use_ampdu(ic,ni));
 ieee80211_node_trigger_addba_req(ni,0);
 CHECK(timeout_pending(&ni->ni_addba_req_to[0]));
 timeout_add_msec(&ni->ni_addba_req_to[0],1); /* Accelerate the actual callback. */
 qwzmac_spl_unlock();
 for(unsigned t=0;t<1000;++t) {
  delay(1000);qwzmac_spl_lock();int done=responses!=0;qwzmac_spl_unlock();if(done)break;
 }
 qwzmac_spl_lock();
 struct ieee80211_tx_ba *ba=&ni->ni_tx_ba[0];
 CHECK(responses==1 && ba->ba_state==IEEE80211_BA_REQUESTED);
 CHECK(ba->ba_ni==ni && ba->ba_winstart==0x123);
 CHECK(timeout_pending(&ba->ba_to));
 struct mbuf *m=m_gethdr(M_NOWAIT,MT_DATA);CHECK(m!=NULL);
 if(m) {
  m->m_len=m->m_pkthdr.len=sizeof(struct ieee80211_frame)+9;
  uint8_t *p=mtod(m,uint8_t *);memset(p,0,m->m_len);p+=sizeof(struct ieee80211_frame);
  p[0]=IEEE80211_CATEG_BA;p[1]=IEEE80211_ACTION_ADDBA_RESP;p[2]=ba->ba_token+1;
  LE_WRITE_2(p+5,IEEE80211_ADDBA_BA_POLICY|(64<<IEEE80211_ADDBA_BUFSZ_SHIFT));
  ieee80211_recv_addba_resp(ic,m,ni);CHECK(!tx_starts && timeout_pending(&ba->ba_to));
  p[2]=ba->ba_token;ieee80211_recv_addba_resp(ic,m,ni);
  CHECK(tx_starts==1 && ba->ba_state==IEEE80211_BA_REQUESTED && !timeout_pending(&ba->ba_to));
  ieee80211_addba_resp_accept(ic,ni,0);CHECK(ba->ba_state==IEEE80211_BA_AGREED);
  m_freem(m);
 }
 ieee80211_node_tx_ba_clear(ni,0);
 CHECK(ieee80211_addba_request(NULL,ni,0,0)==EINVAL);
 CHECK(ieee80211_addba_request(ic,NULL,0,0)==EINVAL);
 CHECK(ieee80211_addba_request(ic,ni,0,IEEE80211_NUM_TID)==EINVAL);
 for(unsigned bad=0;bad<5;++bad) {
  ni->ni_ic=bad==0?NULL:ic;ic->ic_state=bad==1?IEEE80211_S_SCAN:IEEE80211_S_RUN;
  ic->ic_bss=bad==2?NULL:ni;ni->ni_port_valid=bad!=3;
  ic->ic_if.if_flags=bad==4?0:IFF_RUNNING;
  unsigned before=responses;
  timeout_add_msec(&ni->ni_addba_req_to[0],1);
  qwzmac_spl_unlock();delay(30000);qwzmac_spl_lock();
  CHECK(!timeout_pending(&ni->ni_addba_req_to[0]));
  CHECK(responses==before && ba->ba_state==IEEE80211_BA_INIT);
 }
 ni->ni_ic=ic;ic->ic_bss=ni;ni->ni_port_valid=1;ic->ic_state=IEEE80211_S_RUN;
 ic->ic_if.if_flags=IFF_RUNNING;
 qwzmac_spl_unlock();
}
void test_he_ba(int *checks,int *failures)
{
 struct ieee80211com *ic=&ba_ic;struct ieee80211_node *ni=&ba_ni;
 for(unsigned variant=0;variant<11;++variant) {
  memset(ic,0,sizeof(*ic));memset(ni,0,sizeof(*ni));
  ic->ic_bss=ni;ic->ic_state=IEEE80211_S_RUN;ic->ic_opmode=IEEE80211_M_STA;
  ic->ic_flags=IEEE80211_F_RSNON;ic->ic_caps=IEEE80211_C_TX_AMPDU;
  ic->ic_ampdu_rx_start=start_rx;ic->ic_ampdu_rx_stop=stop_rx;ic->ic_send_mgmt=send_action;
  ni->ni_ic=ic;ni->ni_flags=IEEE80211_NODE_HE|IEEE80211_NODE_QOS;ni->ni_port_valid=1;
  ni->ni_rsnprotos=IEEE80211_PROTO_RSN;
  starts=stops=responses=status=bar_calls=0;start_error=EBUSY;
  if(variant==1)ni->ni_flags=IEEE80211_NODE_HT|IEEE80211_NODE_QOS;
  if(variant==2)ni->ni_flags=IEEE80211_NODE_QOS;
  if(variant==3)ni->ni_port_valid=0;
  if(variant==4)ic->ic_state=IEEE80211_S_ASSOC;
  if(variant==5)ic->ic_tid_noack=1;
  if(variant==7)start_error=EIO;
  struct mbuf *m=m_gethdr(M_NOWAIT,MT_DATA);
  CHECK(m!=NULL);if(!m)continue;
  m->m_len=m->m_pkthdr.len=sizeof(struct ieee80211_frame)+9;
  uint8_t *f=mtod(m,uint8_t *);memset(f,0,m->m_len);f+=sizeof(struct ieee80211_frame);
  f[0]=IEEE80211_CATEG_BA;f[1]=IEEE80211_ACTION_ADDBA_REQ;f[2]=5;
  unsigned window=variant==8?256:variant==9?0:64;
  LE_WRITE_2(f+3,IEEE80211_ADDBA_BA_POLICY|(window<<IEEE80211_ADDBA_BUFSZ_SHIFT));
  LE_WRITE_2(f+7,0x123<<4);
  if(variant==6)m->m_len--;
  if(variant==10)LE_WRITE_2(f+3,window<<IEEE80211_ADDBA_BUFSZ_SHIFT); // unsupported delayed BA
  ieee80211_recv_addba_req(ic,m,ni);
  int eligible=variant==0||variant==1||variant==7||variant==8||variant==9;
  CHECK(starts==(unsigned)eligible);
  if(eligible && start_error==EBUSY) {
   CHECK(ni->ni_rx_ba[0].ba_state==IEEE80211_BA_REQUESTED && ni->ni_rx_ba[0].ba_buf!=NULL);
   CHECK(ni->ni_rx_ba[0].ba_winsize==64);CHECK(!responses);
   ieee80211_addba_req_accept(ic,ni,0);
   CHECK(ni->ni_rx_ba[0].ba_state==IEEE80211_BA_AGREED);
   CHECK(responses==1 && status==IEEE80211_STATUS_SUCCESS);
   CHECK(ieee80211_can_use_ampdu(ic,ni));
   ic->ic_flags=0;CHECK(!ieee80211_can_use_ampdu(ic,ni));ic->ic_flags=IEEE80211_F_RSNON;
   // Retain the original RSN-only aggregation gate; no unencrypted bypass.
   memset(f,0,9);LE_WRITE_2(f,0);LE_WRITE_2(f+2,0x124<<4);
   m->m_len=sizeof(struct ieee80211_frame_min)+4;
   memcpy(mtod(m,uint8_t *)+sizeof(struct ieee80211_frame_min),f,4);
   ieee80211_recv_bar(ic,m,ni);CHECK(bar_calls==1);
   f=mtod(m,uint8_t *)+sizeof(struct ieee80211_frame);memset(f,0,6);
   f[0]=IEEE80211_CATEG_BA;f[1]=IEEE80211_ACTION_DELBA;
   LE_WRITE_2(f+2,IEEE80211_DELBA_INITIATOR);
   m->m_len=sizeof(struct ieee80211_frame)+6;
   ieee80211_recv_delba(ic,m,ni);
   CHECK(stops==1 && ni->ni_rx_ba[0].ba_state==IEEE80211_BA_INIT && !ni->ni_rx_ba[0].ba_buf);
  } else CHECK(!ni->ni_rx_ba[0].ba_buf);
  m_freem(m);ieee80211_node_cleanup(ic,ni);
 }
}
