/* Production WMI translator/firmware channel table at a mock transport edge. */
#include "../build/test/qwx6_impl.c"
static struct qwx_softc six_sc;
static struct ifmedia_entry six_media;
static struct channel_param six_submitted[128];
static unsigned six_submitted_count;
int qwx6_table_error;
unsigned qwx6_table_count(void) {return six_submitted_count;}
static unsigned country_current,country_init,country_radio;
static char country_alpha[3];
static int country_error;
static unsigned country_11d_starts;
int qwx_wmi_send_11d_scan_start_cmd(struct qwx_softc *sc,struct wmi_11d_scan_start_params *p,uint8_t pdev)
{(void)sc;(void)p;(void)pdev;++country_11d_starts;return 0;}
int qwx_wmi_send_set_current_country_cmd(struct qwx_softc *sc,int radio,struct wmi_set_current_country_params *p)
{ (void)sc;++country_current;country_radio=radio;memcpy(country_alpha,p->alpha2,3);return country_error; }
int qwx_wmi_send_init_country_cmd(struct qwx_softc *sc,int radio,struct wmi_init_country_params *p)
{ (void)sc;++country_init;country_radio=radio;if(p->flags!=ALPHA_IS_SET)return EINVAL;memcpy(country_alpha,p->cc_info.alpha2,3);return country_error; }
int qwx_wmi_send_scan_chan_list_cmd(struct qwx_softc *sc,uint8_t pdev,struct scan_chan_list_params *p)
{
 (void)sc;(void)pdev;six_submitted_count=p->nallchans;
 if(qwx6_table_error)return qwx6_table_error;
 if(p->nallchans>128)return EINVAL;
 memcpy(six_submitted,p->ch_param,p->nallchans*sizeof(*p->ch_param));return 0;
}
u_int nfa_six_ieee2mhz(u_int ch,u_int flags) {return flags&IEEE80211_CHAN_2GHZ ? 2407+5*ch : 5000+5*ch;}
u_int nfa_six_chan2ieee(struct ieee80211com *ic,const struct ieee80211_channel *c){return c-ic->ic_channels;}
/* Link to the existing compat IEEE conversion via a local transport-boundary shim. */
#define CHECK(c) do { ++*checks;if(!(c)){++*failures;qwzmac_log("FAIL 6GHz %d: %s\n",__LINE__,#c);} } while(0)
static struct mbuf *fixture(unsigned client_type,unsigned phy,unsigned status)
{
 struct wmi_reg_chan_list_cc_ext_event e={0};
 e.num_2ghz_reg_rules=1;e.num_5ghz_reg_rules=2;e.client_type=client_type;
 e.max_bw_6ghz_ap_lpi=160;e.max_bw_6ghz_client_lpi[0]=160;e.max_bw_6ghz_client_lpi[1]=160;
 e.num_6ghz_reg_rules_ap_lpi=1;e.num_6ghz_reg_rules_client_lpi[0]=1;
 e.num_6ghz_reg_rules_client_lpi[1]=1;e.phy_id=phy;e.status_code=status;
 memcpy(&e.alpha2,"US",2);
 struct wmi_regulatory_ext_rule rules[6];memset(rules,0,sizeof(rules));
 unsigned lo[]={2402,5170,5925,5925,5925,6425},hi[]={2482,5330,7125,7125,7125,6525};
 for(unsigned i=0;i<6;++i) {
  rules[i].tlv_header=FIELD_PREP(WMI_TLV_TAG,WMI_TAG_REGULATORY_RULE_EXT_STRUCT)|FIELD_PREP(WMI_TLV_LEN,sizeof(rules[i])-4);
  rules[i].freq_info=FIELD_PREP(REG_RULE_START_FREQ,lo[i])|FIELD_PREP(REG_RULE_END_FREQ,hi[i]);
  rules[i].bw_pwr_info=FIELD_PREP(REG_RULE_MAX_BW,160)|FIELD_PREP(REG_RULE_REG_PWR,23);
 }
 struct mbuf *m=m_gethdr(M_NOWAIT,MT_DATA);size_t size=4+sizeof(e)+4+4+sizeof(rules);
 MCLGETL(m,M_NOWAIT,size+32);uint8_t *p=mtod(m,uint8_t *);
 uint32_t h=FIELD_PREP(WMI_TLV_TAG,WMI_TAG_REG_CHAN_LIST_CC_EXT_EVENT)|FIELD_PREP(WMI_TLV_LEN,sizeof(e));
 memcpy(p,&h,4);memcpy(p+4,&e,sizeof(e));p+=4+sizeof(e);
 h=FIELD_PREP(WMI_TLV_TAG,WMI_TAG_ARRAY_BYTE);memcpy(p,&h,4);p+=4; /* non-adjacent array */
 h=FIELD_PREP(WMI_TLV_TAG,WMI_TAG_ARRAY_STRUCT)|FIELD_PREP(WMI_TLV_LEN,sizeof(rules));
 memcpy(p,&h,4);memcpy(p+4,rules,sizeof(rules));m->m_len=m->m_pkthdr.len=size;return m;
}
static int parse(struct mbuf *m)
{
 struct cur_regulatory_info reg={0};int err=qwx_pull_reg_chan_list_ext_update_ev(&six_sc,m,&reg);
 if(reg.reg_rules_2ghz_ptr)free(reg.reg_rules_2ghz_ptr,M_DEVBUF,reg.num_2ghz_reg_rules*sizeof(struct cur_reg_rule));
 if(reg.reg_rules_5ghz_ptr)free(reg.reg_rules_5ghz_ptr,M_DEVBUF,reg.num_5ghz_reg_rules*sizeof(struct cur_reg_rule));
 m_freem(m);return err;
}
#include "qwx6_wire_test.inc"
static unsigned reg_scan_requests;
static int reg_newstate(struct ieee80211com *ic,enum ieee80211_state state,int arg)
{(void)ic;(void)arg;if(state==IEEE80211_S_SCAN)++reg_scan_requests;return 0;}
void test_qwx6(int *checks,int *failures)
{
 memset(&six_sc,0,sizeof(six_sc));six_sc.sc_ic.ic_media.ifm_cur=&six_media;
 test_qwx6_wire(checks,failures);
 struct ieee80211_node active={0};struct ieee80211com *ic=&six_sc.sc_ic;
 ic->ic_bss=&active;active.ni_chan=&ic->ic_channels6[37];
 active.ni_chan->ic_xflags=IEEE80211_CHANX_6GHZ;active.ni_chan->ic_freq=6135;
 active.ni_port_valid=1;ic->ic_state=IEEE80211_S_RUN;ic->ic_if.if_flags=IFF_RUNNING;
 ic->ic_newstate=reg_newstate;ic->ic_if.if_qwzmac_auth_generation=7;
 CHECK(parse(captured_fixture(0))==0);
 CHECK(reg_scan_requests==1 && !active.ni_port_valid && !ic->ic_if.if_qwzmac_auth_generation);
 ic->ic_bss=NULL;ic->ic_if.if_flags=0;ic->ic_state=IEEE80211_S_INIT;

 CHECK(parse(fixture(0,0,0))==0);CHECK(six_sc.sixghz.count==60);
 CHECK(qwzmac_6_find(&six_sc.sixghz,5955));CHECK(qwzmac_6_find(&six_sc.sixghz,7115));
 CHECK(parse(fixture(1,0,0))==0);CHECK(six_sc.sixghz.count==5);
 CHECK(!qwzmac_6_find(&six_sc.sixghz,5955));CHECK(qwzmac_6_find(&six_sc.sixghz,6435));
 /* Linux's discovery regdomain does not require a selected client type. */
 CHECK(parse(fixture(2,0,0))==0);CHECK(six_sc.sixghz.count==60);
 CHECK(parse(fixture(0xffffffff,0,0))==0);CHECK(six_sc.sixghz.count==60);
 /* Empty optional array TLVs are not duplicate rule arrays. */
 struct mbuf *m=fixture(0,0,0);
 uint32_t empty=FIELD_PREP(WMI_TLV_TAG,WMI_TAG_ARRAY_STRUCT);
 memcpy(mtod(m,uint8_t *)+4+sizeof(struct wmi_reg_chan_list_cc_ext_event),&empty,4);
 memcpy(mtod(m,uint8_t *)+m->m_len,&empty,4);m->m_len+=4;m->m_pkthdr.len+=4;
 CHECK(parse(m)==0);CHECK(six_sc.sixghz.count==60);
 /* A second nonempty array must still fail instead of choosing a domain. */
 m=fixture(0,0,0);uint32_t dup=empty|FIELD_PREP(WMI_TLV_LEN,20);
 memcpy(mtod(m,uint8_t *)+m->m_len,&dup,4);
 memset(mtod(m,uint8_t *)+m->m_len+4,0,20);m->m_len+=24;m->m_pkthdr.len+=24;
 CHECK(parse(m)==EPROTO);CHECK(six_sc.sixghz.reg.reason==8);
 CHECK(six_sc.sixghz.count==0);
 CHECK(parse(fixture(0,0,0))==0);
 m=fixture(0,0,0);m->m_len=m->m_pkthdr.len-=1;
 CHECK(parse(m)==EPROTO);CHECK(six_sc.sixghz.count==0);
 CHECK(six_sc.sixghz.reg.reason==1 && six_sc.sixghz.reg.error==EINVAL);
 m=fixture(0,0,0);struct wmi_reg_chan_list_cc_ext_event *e=(void *)(mtod(m,uint8_t *)+4);
 e->num_6ghz_reg_rules_client_vlp[1]=0xffffffff;
 CHECK(parse(m)==EPROTO);CHECK(six_sc.sixghz.count==0);
 CHECK(six_sc.sixghz.reg.reason==4);
 m=fixture(0,0,0);e=(void *)(mtod(m,uint8_t *)+4);e->client_type=0;
 uint32_t *rule_header=(void *)(mtod(m,uint8_t *)+12+sizeof(*e));*rule_header=0;
 CHECK(parse(m)==EPROTO);
 CHECK(six_sc.sixghz.reg.reason==5 && six_sc.sixghz.reg.rule_index==0);
 CHECK(six_sc.sixghz.reg.rule_header==0);
 /* AP-only firmware uses the Linux LPI discovery fallback, still passive. */
 m=fixture(0,0,0);e=(void *)(mtod(m,uint8_t *)+4);
 e->num_6ghz_reg_rules_client_lpi[0]=e->num_6ghz_reg_rules_client_lpi[1]=0;
 CHECK(parse(m)==0);CHECK(six_sc.sixghz.count==60);
 /* A narrower AP rule must intersect a broader client rule. */
 m=fixture(0,0,0);e=(void *)(mtod(m,uint8_t *)+4);
 struct wmi_regulatory_ext_rule *rules=(void *)(mtod(m,uint8_t *)+12+sizeof(*e));
 rules[3].freq_info=FIELD_PREP(REG_RULE_START_FREQ,5925)|FIELD_PREP(REG_RULE_END_FREQ,6425);
 CHECK(parse(m)==0);CHECK(six_sc.sixghz.count==25);
 CHECK(!qwzmac_6_find(&six_sc.sixghz,6435));
 m=fixture(0,0,0);e=(void *)(mtod(m,uint8_t *)+4);e->max_bw_6ghz_ap_lpi=10;
 CHECK(parse(m)==0);CHECK(six_sc.sixghz.count==0);
 CHECK(parse(fixture(0,0,0))==0);
 six_sc.sc_ic.ic_channels[1].ic_freq=2412;six_sc.sc_ic.ic_channels[1].ic_flags=IEEE80211_CHAN_2GHZ;
 six_sc.sc_ic.ic_channels[36].ic_freq=5180;six_sc.sc_ic.ic_channels[36].ic_flags=IEEE80211_CHAN_5GHZ;
 CHECK(qwx_reg_update_chan_list(&six_sc,0)==0);CHECK(six_submitted_count==62);
 for(unsigned i=2;i<six_submitted_count;++i) {
  CHECK(six_submitted[i].is_chan_passive && six_submitted[i].allow_he);
  CHECK(!six_submitted[i].allow_ht && !six_submitted[i].allow_vht);
  CHECK(six_submitted[i].phy_mode==MODE_11AX_HE20);
  CHECK(six_submitted[i].maxpower==46);
  CHECK(six_submitted[i].psc_channel==qwzmac_6_psc(six_submitted[i].mhz));
 }
 struct wmi_resource_config cfg={0};struct target_resource_config tg={0};
 tg.is_reg_cc_ext_event_supported=1;qwx_wmi_copy_resource_config(&cfg,&tg);
 CHECK(cfg.host_service_flags==(1U<<WMI_CFG_HOST_SERVICE_FLAG_REG_CC_EXT));
 tg.is_reg_cc_ext_event_supported=0;qwx_wmi_copy_resource_config(&cfg,&tg);CHECK(cfg.host_service_flags==0);
 struct scan_req_params param={0};struct wmi_start_scan_cmd cmd={0};
 param.scan_f_passive=1;param.scan_f_strict_passive_pch=1;qwx_wmi_copy_scan_event_cntrl_flags(&cmd,&param);
 CHECK((cmd.scan_ctrl_flags&(WMI_SCAN_FLAG_PASSIVE|WMI_SCAN_FLAG_STRICT_PASSIVE_ON_PCHN))==(WMI_SCAN_FLAG_PASSIVE|WMI_SCAN_FLAG_STRICT_PASSIVE_ON_PCHN));
 /* Production country transport selection. A sent hint never grants rules. */
 unsigned old_count=six_sc.sixghz.count;six_sc.num_radios=1;
 qwzmac_country_name[0]=0;qwx_configured_country(&six_sc);CHECK(!country_current && !country_init);
 memcpy(qwzmac_country_name,"US",3);six_sc.hw_params.current_cc_support=1;
 qwx_configured_country(&six_sc);CHECK(country_current==1 && country_radio==0);
 CHECK(six_sc.regdom_set_by_user);
 struct qwx_vif vif={0};vif.vdev_id=3;
 setbit(six_sc.wmi.svc_map,WMI_TLV_SERVICE_11D_OFFLOAD);
 six_sc.sc_ic.ic_opmode=IEEE80211_M_STA;
 six_sc.state_11d=ATH11K_11D_PREPARING;
 six_sc.completed_11d_scan=0;six_sc.vdev_id_11d_scan=QWX_11D_INVALID_VDEV_ID;
 qwx_mac_11d_scan_start(&six_sc,&vif);
 CHECK(country_11d_starts==0 && six_sc.state_11d==ATH11K_11D_IDLE);
 CHECK(six_sc.completed_11d_scan==1);
 CHECK(!memcmp(country_alpha,"US",3));CHECK(six_sc.sixghz.count==old_count);
 six_sc.hw_params.current_cc_support=0;country_error=EIO;
 qwx_configured_country(&six_sc);CHECK(country_init==1);CHECK(!memcmp(country_alpha,"US",3));
 CHECK(!six_sc.regdom_set_by_user);
 six_sc.state_11d=ATH11K_11D_PREPARING;
 qwx_mac_11d_scan_start(&six_sc,&vif);
 CHECK(country_11d_starts==1 && six_sc.state_11d==ATH11K_11D_RUNNING);
 CHECK(six_sc.vdev_id_11d_scan==vif.vdev_id);
 CHECK(six_sc.sixghz.count==old_count);
 six_sc.num_radios=0;qwx_configured_country(&six_sc);CHECK(country_init==1);
 six_sc.num_radios=0xff;qwx_configured_country(&six_sc);CHECK(country_init==1);
 memset(qwzmac_country_name,0,3);
}
