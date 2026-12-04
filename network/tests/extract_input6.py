from pathlib import Path
s=Path('openbsd/sys/net80211/ieee80211_input.c').read_text()
print(s[:s.index('\nstruct\tmbuf *ieee80211_input_hwdecrypt')])
for name in ['ieee80211_parse_edca_params_body','ieee80211_parse_edca_params','ieee80211_parse_wmm_params','ieee80211_parse_wmm_qosinfo','ieee80211_setup_uapsd','ieee80211_recv_assoc_resp']:
 a=s.index('\n'+name+'(');a=s.rfind('\n',0,a)+1;print(s[a:s.index('\n}\n',a)+3])
s=Path('openbsd/sys/net80211/ieee80211_proto.c').read_text()
for name in ['ieee80211_ht_negotiate','ieee80211_vht_negotiate','ieee80211_he_negotiate']:
 a=s.index('\n'+name+'(');a=s.rfind('\n',0,a)+1;print(s[a:s.index('\n}\n',a)+3])
