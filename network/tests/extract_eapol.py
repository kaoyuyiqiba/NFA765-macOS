"""Test real M1 -> PMKSA -> M2 -> ifqueue code; hardware only is absent."""
from pathlib import Path
import os
s=Path(os.environ.get('SAE_SESSION_SOURCE','adapter/sixghz.c')).read_text()
name='qwx_6_reset_session'
a=s.index('\n'+name+'(');a=s.rfind('\n',0,a)+1
print(s[a:s.index('\n}\n',a)+3])
for path,names in [
 (os.environ.get('PAE_OUTPUT_SOURCE','openbsd/sys/net80211/ieee80211_pae_output.c'),['ieee80211_get_eapol_key','ieee80211_send_eapol_key','ieee80211_send_4way_msg2']),
 ('openbsd/sys/net80211/ieee80211_pae_input.c',['ieee80211_recv_4way_msg1'])]:
 s=Path(path).read_text()
 if path.endswith('ieee80211_pae_input.c'):
  name='nfa_wpa2_trace'
  a=s.index('\n'+name+'(');a=s.rfind('\n',0,a)+1
  print(s[a:s.index('\n}\n',a)+3])
 for name in names:
  a=s.index('\n'+name+'(');a=s.rfind('\n',0,a)+1
  print(s[a:s.index('\n}\n',a)+3])
