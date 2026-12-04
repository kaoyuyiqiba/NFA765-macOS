"""Compile unchanged production peer parameter builders, without hardware."""
import pathlib,sys
source=pathlib.Path(sys.argv[1]).read_text()
print(source[:source.index('\n#include')])
for name in ('qwx_peer_assoc_h_basic','qwx_peer_assoc_h_crypto','qwx_mac_rate_is_cck','qwx_peer_assoc_h_rates','qwx_peer_assoc_h_phymode','qwx_parse_mpdudensity','qwx_peer_assoc_h_ht','qwx_peer_assoc_h_qos','qwx_peer_assoc_prepare','qwx_wmi_copy_peer_flags'):
 start=source.index('\n'+name+'(')
 start=source.rfind('\n',0,start)+1
 end=source.index('\n}\n',start)+3
 print(source[start:end])
