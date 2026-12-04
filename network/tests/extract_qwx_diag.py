"""Production completion observations and failed-recovery cleanup; mock HW only."""
import pathlib,sys,os
s=pathlib.Path(sys.argv[1]).read_text()
print('''#define getnsecuptime nfa_diag_uptime
#define qwx_init nfa_diag_init
#define qwx_stop nfa_diag_stop
''')
print(s[:s.index('\n#include <dev/ic/qwxvar.h>')]+'\n#include <dev/ic/qwxvar.h>')
print('int nfa_diag_init(struct ifnet *); void nfa_diag_stop(struct ifnet *);')
current=s
for name in ['qwx_mac_hw_ratecode_to_legacy_rate','qwx_dp_tx_status_parse','qwx_tx_observe_completion','qwx_init_task']:
    s=pathlib.Path(os.environ['DIAG_OLD_SOURCE']).read_text() if name!='qwx_tx_observe_completion' and os.environ.get('DIAG_OLD_SOURCE') else current
    a=s.index('\n'+name+'(');a=s.rfind('\n',0,a)+1
    if s[:a].splitlines()[-1].startswith('static '):a=s.rfind('\n',0,a-1)+1
    b=s.index('\n}\n',a)+3
    print(s[a:b])
