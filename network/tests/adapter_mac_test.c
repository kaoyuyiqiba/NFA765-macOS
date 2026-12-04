/* Real MAC transaction, compat locks/PMKSA, and fault-injected hardware. */
#include "../build/test/mac_impl.c"
static struct qwx_softc mac_sc;
static unsigned starts, stops;
static int fail_start, fail_all, fail_ioctl;
static uint8_t on_air[6];
int qwzmac_mgmt_busy(struct qwzmac_dev *qd)
{ return !qd || !qd->attached || qd->dev != (struct device *)&mac_sc; }
int ieee80211_ioctl(struct ifnet *ifp, u_long cmd, caddr_t data)
{
 if(fail_ioctl)return EIO;
 if(cmd!=SIOCS80211NWID)return EINVAL;
 struct ieee80211_nwid *nwid=(void *)((struct ifreq *)data)->ifr_data;
 if(nwid->i_len)return EINVAL;
 struct ieee80211com *ic=(void *)ifp;
 ic->ic_des_esslen=0;memset(ic->ic_des_essid,0,sizeof(ic->ic_des_essid));
 return ENETRESET;
}
void qwx_stop(struct ifnet *ifp)
{ ++stops;ifp->if_flags&=~IFF_RUNNING;((struct ieee80211com *)ifp)->ic_state=IEEE80211_S_INIT; }
int qwx_init(struct ifnet *ifp)
{
 ++starts;if(fail_all || (fail_start && starts==1))return EIO;
 memcpy(on_air,((struct arpcom *)ifp)->ac_enaddr,6);
 ifp->if_flags|=IFF_RUNNING;return 0;
}
#define CHECK(c) do {++*checks;if(!(c)){++*failures;qwzmac_log("FAIL MAC %u: %s\n",__LINE__,#c);}}while(0)
void test_adapter_mac(int *checks,int *failures)
{
 const uint8_t factory[6]={0x38,0xd5,0x7a,0xdf,0x5a,0x81};
 const uint8_t private_mac[6]={0x02,1,2,3,4,5}, multicast[6]={1,2,3,4,5,6},zero[6]={0};
 for(unsigned mode=0;mode<5;++mode) {
  memset(&mac_sc,0,sizeof(mac_sc));
  struct ieee80211com *ic=&mac_sc.sc_ic;struct ifnet *ifp=&ic->ic_if;
  struct qwzmac_dev qd={.dev=(struct device *)&mac_sc,.attached=1};
  rw_init(&mac_sc.ioctl_rwl,"test-mac");TAILQ_INIT(&ic->ic_pmksa);
  memcpy(ic->ic_myaddr,factory,6);if_setlladdr(ifp,factory);memcpy(on_air,factory,6);
  ifp->if_flags=mode==1?0:IFF_UP|IFF_RUNNING;
  starts=stops=0;fail_start=mode==2;fail_all=mode==3;fail_ioctl=mode==4;
  CHECK(qwzmac_qwz_set_mac(&qd,NULL)==EINVAL);
  CHECK(qwzmac_qwz_set_mac(&qd,multicast)==EINVAL);
  CHECK(qwzmac_qwz_set_mac(&qd,zero)==EINVAL);
  CHECK(qwzmac_qwz_set_mac(NULL,private_mac)==EBUSY);
  CHECK(qwzmac_qwz_set_mac(&qd,factory)==0 && !starts && !stops);
  memset(ic->ic_psk,0x5a,32);memset(qd.psk,0x5a,32);
  memset(ic->ic_nonce,0x5a,32);qd.have_net=1;qd.ssid_len=4;memcpy(qd.ssid,"test",4);
  ic->ic_flags|=IEEE80211_F_RSNON|IEEE80211_F_PSK;
  uint8_t key[32]={0},id[16]={0};CHECK(ieee80211_pmksa_add_sae(ic,factory,key,id,0)!=NULL);
  int error=qwzmac_qwz_set_mac(&qd,private_mac);
  CHECK(error==(mode>=2?EIO:0));CHECK(TAILQ_EMPTY(&ic->ic_pmksa));
  CHECK(!qd.have_net && !qd.ssid_len && !ic->ic_if.if_qwzmac_auth_generation);
  CHECK(!(ic->ic_flags&(IEEE80211_F_RSNON|IEEE80211_F_PSK)));
  for(unsigned n=0;n<32;++n)CHECK(!ic->ic_psk[n] && !qd.psk[n] && !ic->ic_nonce[n]);
  CHECK(!memcmp(ic->ic_myaddr,mode>=2?factory:private_mac,6));
  CHECK(!memcmp(((struct arpcom *)ifp)->ac_enaddr,ic->ic_myaddr,6));
  uint8_t active[6];CHECK(!qwzmac_qwz_active_mac(&qd,active));
  CHECK(!memcmp(active,ic->ic_myaddr,6));
  if(mode==0) {
   CHECK(starts==1 && stops==1 && !memcmp(on_air,private_mac,6));
   CHECK(qwzmac_qwz_set_mac(&qd,factory)==0 && starts==2 && stops==2);
   CHECK(!memcmp(on_air,factory,6));
   for(unsigned cycle=0;cycle<16;++cycle) {
    uint8_t rotated[6]={2,0x11,0x22,0x33,0x44,(uint8_t)cycle};
    CHECK(!qwzmac_qwz_set_mac(&qd,rotated));
    CHECK(!memcmp(on_air,rotated,6) && !memcmp(ic->ic_myaddr,rotated,6));
    CHECK(starts==cycle+3 && stops==cycle+3);
    CHECK(!qwzmac_qwz_set_mac(&qd,rotated) && starts==cycle+3 && stops==cycle+3);
   }
   CHECK(!qwzmac_qwz_set_mac(&qd,factory) && !memcmp(on_air,factory,6));
  } else if(mode==1)CHECK(!starts && !stops && !(ifp->if_flags&IFF_RUNNING));
  else if(mode==2)CHECK(starts==2 && stops==2 && (ifp->if_flags&IFF_RUNNING) && !memcmp(on_air,factory,6));
  else if(mode==3)CHECK(starts==2 && stops==3 && !(ifp->if_flags&IFF_RUNNING));
  else CHECK(starts==1 && stops==2 && (ifp->if_flags&IFF_RUNNING));
 }
}
