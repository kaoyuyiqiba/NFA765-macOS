/* Production association RX and HE negotiation; framework transitions mocked. */
#define ieee80211_setmode input6_setmode
#define ieee80211_reset_erp input6_reset_erp
#define ieee80211_set_shortslottime input6_shortslot
#define ieee80211_setup_rates input6_setup_rates
#define ieee80211_node_abg_mode input6_abg_mode
#include "../adapter/internal.h"
#include "../build/test/input6_impl.c"
static unsigned run_requests,legacy_rates;
static unsigned comeback_sends,comeback_type;
static int input6_send_mgmt(struct ieee80211com *ic,struct ieee80211_node *ni,int type,int a,int b)
{(void)ic;(void)ni;(void)a;(void)b;++comeback_sends;comeback_type=type;return 0;}
int input6_setmode(struct ieee80211com *ic,enum ieee80211_phymode mode) {ic->ic_curmode=mode;return 0;}
void input6_reset_erp(struct ieee80211com *ic) {(void)ic;}
void input6_shortslot(struct ieee80211com *ic,int b) {(void)ic;(void)b;}
int input6_setup_rates(struct ieee80211com *ic,struct ieee80211_node *ni,const uint8_t *r,const uint8_t *x,int f)
{(void)ic;(void)ni;(void)r;(void)x;(void)f;++legacy_rates;return 0;}
enum ieee80211_phymode input6_abg_mode(struct ieee80211com *ic,struct ieee80211_node *ni)
{(void)ic;(void)ni;return IEEE80211_MODE_11A;}
static int input6_newstate(struct ieee80211com *ic,enum ieee80211_state state,int arg)
{(void)ic;(void)arg;if(state==IEEE80211_S_RUN)++run_requests;return 0;}
#define CHECK(c) do { ++*checks; if (!(c)) { ++*failures; qwzmac_log("FAIL INPUT6 %d: %s\n",__LINE__,#c); } } while(0)
static struct ieee80211com input_ic;
static struct ieee80211_node input_ni;
static void input_reset(void)
{
 struct ieee80211com *ic=&input_ic;struct ieee80211_node *ni=&input_ni;
 memset(ic,0,sizeof(*ic));memset(ni,0,sizeof(*ni));
 ic->ic_bss=ni;ic->ic_state=IEEE80211_S_ASSOC;ic->ic_opmode=IEEE80211_M_STA;
 ni->ni_ic=ic;ni->ni_rsnakms=IEEE80211_AKM_SAE;ic->ic_if.if_flags=IFF_RUNNING;
 ieee80211_node_set_timeouts(ni);ic->ic_send_mgmt=input6_send_mgmt;
 ic->ic_newstate=input6_newstate;ic->ic_modecaps=1<<IEEE80211_MODE_11AX;
 ic->ic_flags=IEEE80211_F_HEON|IEEE80211_F_RSNON;ic->ic_he_rxmcs_80=0xfffa;
 ni->ni_chan=&ic->ic_channels6[37];ni->ni_chan->ic_freq=6135;
 ni->ni_chan->ic_xflags=IEEE80211_CHANX_6GHZ|IEEE80211_CHANX_HE;
 ni->ni_flags=IEEE80211_NODE_MFP;ni->ni_he_basic_mcs=0xfffa;
 run_requests=legacy_rates=comeback_sends=comeback_type=0;
}
void test_input6(int *checks,int *failures)
{
 uint8_t frame[128]={0x10};frame[24]=0x11;frame[28]=1;frame[29]=0xc0;
 uint8_t *p=frame+30;
 *p++=255;*p++=22;*p++=35;memset(p,0,17);p+=17;
 *p++=0xfa;*p++=0xff;*p++=0xfa;*p++=0xff;
 unsigned heop=p-frame;uint8_t op[]={255,12,36,0,0,2,0,0xfa,0xff,37,3,39,0,0};
 memcpy(p,op,sizeof(op));p+=sizeof(op);
 unsigned cap=p-frame;*p++=255;*p++=3;*p++=59;*p++=0xb8;*p++=0xc3;
 unsigned length=p-frame;
 for(unsigned variant=0;variant<9;++variant) {
  input_reset();struct mbuf *m=m_gethdr(M_NOWAIT,MT_DATA);
  MCLGET(m,M_NOWAIT);memcpy(mtod(m,void *),frame,length);m->m_len=m->m_pkthdr.len=length;
  uint8_t *f=mtod(m,uint8_t *);
  switch(variant) {
   case 1:m->m_len=m->m_pkthdr.len=cap;break; // missing mandatory HE6 band cap
   case 2:f[heop+9]=1;break; // wrong primary
   case 3:input_ni.ni_flags=0;break; // no negotiated PMF
   case 4:f[length]=0;m->m_len=m->m_pkthdr.len=length+1;break; // trailing partial IE
   case 5:f[32]=34;break; // missing HE capability
   case 6:f[cap+4]=0xc5;break; // reserved SMPS
   case 7:memcpy(f+length,f+30,24);m->m_len=m->m_pkthdr.len=length+24;break; // duplicate HE
   case 8:f[length]=45;f[length+1]=0;m->m_len=m->m_pkthdr.len=length+2;break; // forbidden legacy HT
  }
  qwzmac_spl_lock();
  if(!variant) {
   const uint8_t interval[]={56,5,3,10,0,0,0};
   CHECK(ieee80211_node_assoc_comeback(&input_ni,interval,sizeof(interval),0));
   CHECK(timeout_pending(&input_ni.ni_assoc_comeback_to));
  }
  ieee80211_recv_assoc_resp(&input_ic,m,&input_ni,0);
  if(!variant)CHECK(!timeout_pending(&input_ni.ni_assoc_comeback_to));
  qwzmac_spl_unlock();
  CHECK(run_requests==(variant==0));CHECK(!legacy_rates);
  if(!variant) {CHECK(input_ni.ni_flags&IEEE80211_NODE_HE);CHECK(input_ni.ni_rsn_supp_state==RSNA_SUPP_PTKSTART);CHECK(input_ni.ni_he_6ghz_op_valid);}
  m_freem(m);ieee80211_node_cleanup(&input_ic,&input_ni);
 }

 /* Actual status-30 parser -> production timer -> Association Request,
  * retaining the current SAE/PMKSA transaction as Linux mac80211 does. */
 for(unsigned variant=0;variant<15;++variant) {
  input_reset();struct ieee80211com *ic=&input_ic;struct ieee80211_node *ni=&input_ni;
  struct mbuf *m=m_gethdr(M_NOWAIT,MT_DATA);CHECK(m!=NULL);if(!m)continue;
  uint8_t *f=mtod(m,uint8_t *);memset(f,0,64);f[0]=0x10;f[26]=30;
  const uint8_t interval[]={56,5,3,10,0,0,0};memcpy(f+30,interval,7);
  m->m_len=m->m_pkthdr.len=37;
  switch(variant) {
   case 1:m->m_len=30;break;
   case 2:f[32]=1;break;
   case 3:m->m_len=36;break;
   case 4:memcpy(f+37,interval,7);m->m_len=44;break;
   case 5:memset(f+33,0xff,4);break;
   case 6:memset(f+33,0,4);break;
   case 7:f[10]=1;break; // wrong AP source
   case 8:ic->ic_state=IEEE80211_S_SCAN;break;
   case 9:ni->ni_port_valid=1;break;
   case 10:ni->ni_chan->ic_xflags=0;break;
   case 11:ni->ni_ic=NULL;break;
   case 12:ni->ni_rsnakms=IEEE80211_AKM_PSK;break;
  }
  qwzmac_spl_lock();
  ieee80211_recv_assoc_resp(ic,m,ni,0);
  int allowed=variant==0 || variant==13 || variant==14;
  CHECK((timeout_pending(&ni->ni_assoc_comeback_to)!=0)==allowed);
  CHECK(!run_requests && !comeback_sends && ni->ni_port_valid==(int)(variant==9));
  if(allowed) {
   CHECK(ni->ni_assoc_comeback_count==1 && ic->ic_mgt_timer>=6);
   ieee80211_recv_assoc_resp(ic,m,ni,0);
   CHECK(ni->ni_assoc_comeback_count==1); // no deadline extension on duplicate
   if(variant==13) ic->ic_state=IEEE80211_S_SCAN;
   if(variant==14) ieee80211_node_cleanup(ic,ni);
   else timeout_add_msec(&ni->ni_assoc_comeback_to,1);
   qwzmac_spl_unlock();delay(30000);qwzmac_spl_lock();
   CHECK(comeback_sends==(unsigned)(variant==0));
   if(variant==0) {
    CHECK(comeback_type==IEEE80211_FC0_SUBTYPE_ASSOC_REQ);
    ieee80211_recv_assoc_resp(ic,m,ni,0);CHECK(ni->ni_assoc_comeback_count==2);
    timeout_del(&ni->ni_assoc_comeback_to);
    ieee80211_recv_assoc_resp(ic,m,ni,0);
    CHECK(ni->ni_assoc_comeback_count==2 && !timeout_pending(&ni->ni_assoc_comeback_to));
   }
  }
  ieee80211_node_cleanup(ic,ni);m_freem(m);qwzmac_spl_unlock();
 }
}
