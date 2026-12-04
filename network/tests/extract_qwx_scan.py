"""Exercise production scan transitions; substitute hardware/net80211 boundaries."""
import pathlib, sys
source = pathlib.Path(sys.argv[1]).read_text()
print('''#define ieee80211_end_scan nfa_test_end_scan
#define ieee80211_chan2ieee nfa_test_chan2ieee
#define ieee80211_setmode nfa_test_setmode
''')
print(source[:source.index('\n#include <dev/ic/qwxvar.h>')] + '\n#include <dev/ic/qwxvar.h>')
print('''
int qwx_pull_scan_ev(struct qwx_softc *, struct mbuf *, struct wmi_scan_event *);
void qwx_wmi_event_scan_bss_chan(struct qwx_softc *);
void qwx_wmi_event_scan_foreign_chan(struct qwx_softc *, uint32_t);
void qwx_mac_11d_scan_start(struct qwx_softc *, struct qwx_vif *);
void qwx_wmi_start_scan_init(struct qwx_softc *, struct scan_req_params *);
int qwx_start_scan(struct qwx_softc *, struct scan_req_params *);
int qwx_reg_update_chan_list(struct qwx_softc *, uint8_t);
#define ATH11K_MAC_SCAN_CMD_EVT_OVERHEAD 200
''')
for name in ('qwx_scan_state_str', 'qwx_mac_scan_finish',
             'qwx_wmi_event_scan_started', 'qwx_wmi_event_scan_completed',
             'qwx_wmi_event_scan_start_failed', 'qwx_scan_event', 'qwx_scan'):
    start = source.index('\n' + name + '(')
    start = source.rfind('\n', 0, start) + 1
    end = source.index('\n}\n', start) + 3
    print(source[start:end])

# Exercise the actual adapter submission with only management readiness and
# net80211 background-worker dispatch replaced by test boundaries.
control = pathlib.Path('adapter/control.c').read_text()
a = control.index('\nqwzmac_qwz_scan_start(')
b = control.index('\n}\n', a) + 3
internal = pathlib.Path('adapter/internal.h').read_text()
a0 = internal.index('struct qwzmac_dev {')
b0 = internal.index('\n};', a0) + 3
print('#include <dev/pci/pcivar.h>')
print('#include <qwzmac/attach.h>')
print('#define QWZMAC_FRAME_MAX (IEEE80211_MAX_LEN + ETHER_HDR_LEN)')
print(internal[a0:b0])
print('static int nfa_test_scan_busy(struct qwzmac_dev *);')
print('static void nfa_test_scan_bg(struct ifnet *);')
print('#define qwzmac_mgmt_busy nfa_test_scan_busy')
print('#define ieee80211_begin_bgscan nfa_test_scan_bg')
print('int' + control[a:b])
