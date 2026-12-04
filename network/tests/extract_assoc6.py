"""Extract real association frame builders; keep net80211 and mbuf code."""
from pathlib import Path
s=Path('openbsd/sys/net80211/ieee80211_output.c').read_text()
print(s[:s.index('\nint\tieee80211_mgmt_output')])

for name in ['ieee80211_add_ssid','ieee80211_add_rates','ieee80211_add_xrates',
    'ieee80211_uapsd_qosinfo','ieee80211_add_qos_capability','ieee80211_add_wme_info','ieee80211_add_rsn_body',
    'ieee80211_add_rsn','ieee80211_add_wpa','ieee80211_add_htcaps','ieee80211_add_vhtcaps',
    'ieee80211_add_hecaps','ieee80211_add_hecaps_6','ieee80211_getmgmt','ieee80211_add_sae_rsnxe','ieee80211_get_assoc_req']:
    start=s.index('\n'+name+'(');start=s.rfind('\n',0,start)+1
    if s[:start].splitlines()[-1].startswith('static '):start=s.rfind('\n',0,start-1)+1
    print(s[start:s.index('\n}\n',start)+3])
