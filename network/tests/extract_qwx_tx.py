"""Production native TX and DMA lifecycle, substituting hardware boundaries only."""
from pathlib import Path
import sys
s=Path(sys.argv[1]).read_text()
print('''#define qwx_tx_find_free_id nfa_data_find_id
#define qwx_dp_tx nfa_data_tx
#define qwx_dp_tx_get_encap_type nfa_data_encap_type
#define qwx_dp_tx_get_tid nfa_data_tid
#define qwx_dp_tx_encap_nwifi nfa_data_encap
#define qwx_hal_tx_cmd_desc_setup nfa_data_desc
#define qwx_hal_srng_access_begin nfa_data_begin
#define qwx_hal_srng_access_end nfa_data_end
#define qwx_hal_srng_src_get_next_entry nfa_data_next
#define qwx_dp_shadow_start_timer nfa_data_timer
#define bus_dmamap_sync nfa_data_sync
#define getnsecuptime nfa_data_time
''')
print(s[:s.index('\n#include <dev/ic/qwxvar.h>')]+'\n#include <dev/ic/qwxvar.h>')
print('''
void nfa_data_begin(struct qwx_softc *,struct hal_srng *);
void nfa_data_end(struct qwx_softc *,struct hal_srng *);
void *nfa_data_next(struct qwx_softc *,struct hal_srng *);
void nfa_data_timer(struct qwx_softc *,struct hal_srng *,struct qwx_hp_update_timer *);
''')
for name in ['qwx_hw_get_mac_from_pdev_id','qwx_tx_find_free_id','qwx_dp_tx_get_encap_type','qwx_dp_tx_get_tid','qwx_dp_tx_encap_nwifi','qwx_hal_tx_cmd_desc_setup','qwx_dp_tx']:
 a=s.index('\n'+name+'(');a=s.rfind('\n',0,a)+1
 if s[:a].splitlines()[-1].startswith('static '):a=s.rfind('\n',0,a-1)+1
 print(s[a:s.index('\n}\n',a)+3])
