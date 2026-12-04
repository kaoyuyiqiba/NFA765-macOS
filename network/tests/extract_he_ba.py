"""Compile actual net80211 aggregation eligibility and RX request handlers."""
from pathlib import Path
import os
for path,names in [
 (os.environ.get('HE_BA_INPUT_SOURCE','openbsd/sys/net80211/ieee80211_input.c'),
  ['ieee80211_recv_addba_req','ieee80211_addba_req_accept','ieee80211_addba_req_refuse','ieee80211_recv_delba','ieee80211_recv_bar','ieee80211_recv_addba_resp','ieee80211_addba_resp_accept','ieee80211_addba_resp_refuse']),
 (os.environ.get('TX_BA_PROTO_SOURCE','openbsd/sys/net80211/ieee80211_proto.c'),['ieee80211_tx_ba_timeout','ieee80211_addba_request','ieee80211_delba_request']),
 (os.environ.get('HE_BA_OUTPUT_SOURCE','openbsd/sys/net80211/ieee80211_output.c'),['ieee80211_can_use_ampdu'])]:
 s=Path(path).read_text()
 for name in names:
  a=s.index('\n'+name+'(');a=s.rfind('\n',0,a)+1
  print(s[a:s.index('\n}\n',a)+3])
