from pathlib import Path
import os
s=Path(os.environ.get('QWX6_SOURCE','openbsd/sys/dev/ic/qwx.c')).read_text()
print(s[:s.index('\n#include <dev/ic/qwxvar.h>')]+'\n#include <dev/ic/qwxvar.h>')
a=s.index('struct qwx_6_reg_parse {');print(s[a:s.index('\nstatic int\nqwx_6_reg_tlv',a)])
print('#define ieee80211_ieee2mhz nfa_six_ieee2mhz')
print('#define ieee80211_chan2ieee nfa_six_chan2ieee')
print('u_int nfa_six_ieee2mhz(u_int,u_int); u_int nfa_six_chan2ieee(struct ieee80211com *,const struct ieee80211_channel *);')
print('int qwx_wmi_tlv_iter(struct qwx_softc *,const void *,size_t,int (*)(struct qwx_softc *,uint16_t,uint16_t,const void *,void *),void *);')
print('int qwx_wmi_send_scan_chan_list_cmd(struct qwx_softc *,uint8_t,struct scan_chan_list_params *);')
print('int qwx_wmi_send_set_current_country_cmd(struct qwx_softc *,int,struct wmi_set_current_country_params *);')
print('int qwx_wmi_send_init_country_cmd(struct qwx_softc *,int,struct wmi_init_country_params *);')
print('int qwx_wmi_send_11d_scan_start_cmd(struct qwx_softc *,struct wmi_11d_scan_start_params *,uint8_t);')
print('#define qwx_mac_11d_scan_start nfa_country_11d_scan_start')
a=s.index('static const struct wmi_tlv_policy wmi_tlv_policies[]');print(s[a:s.index('\n};',a)+3])
for name in ['qwx_wmi_tlv_iter','qwx_create_ext_reg_rules_from_wmi','qwx_6_reg_tlv','qwx_pull_reg_chan_list_ext_update_ev','qwx_reg_update_chan_list','qwx_wmi_copy_resource_config','qwx_wmi_copy_scan_event_cntrl_flags','qwx_configured_country','qwx_mac_11d_scan_start']:
 a=s.index('\n'+name+'(');a=s.rfind('\n',0,a)+1
 if s[a:].startswith(name): a=s.rfind('\n',0,a-1)+1
 b=s.index('\n}\n',a)+3;print(s[a:b])
