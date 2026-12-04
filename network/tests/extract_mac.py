"""Exercise production MAC lifecycle; replace only hardware and ioctl edges."""
from pathlib import Path
s = Path('adapter/control.c').read_text()
print('#include "../../adapter/internal.h"')
for name in ('qwzmac_ioctl80211', 'qwzmac_set_nwid', 'qwzmac_scan_only', 'qwzmac_qwz_active_mac', 'qwzmac_qwz_set_mac'):
    a = s.index('\n' + name + '(')
    a = s.rfind('\n', 0, a - 1) + 1
    print(s[a:s.index('\n}\n', a) + 3])
s = Path('openbsd/sys/net80211/ieee80211_ioctl.c').read_text()
for name in ('ieee80211_disable_wep', 'ieee80211_disable_rsn'):
    a = s.index('\n' + name + '(')
    a = s.rfind('\n', 0, a - 1) + 1
    print(s[a:s.index('\n}\n', a) + 3])
