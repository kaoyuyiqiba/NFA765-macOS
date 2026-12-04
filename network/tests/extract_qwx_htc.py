"""Compile the actual qwx ownership/cleanup paths without hardware.

Only named complete functions are selected; their bodies are never rewritten.
The preamble retains upstream's license, headers and field macros.
"""
import pathlib
import sys

source = pathlib.Path(sys.argv[1]).read_text()
names = ('qwx_ce_intr', 'qwx_htc_alloc_mbuf', 'qwx_htc_send', 'qwx_ce_tx_process_cb', 'qwx_ce_rx_pipe_cleanup',
         'qwx_ce_cleanup_pipes', 'qwx_dp_tx_htt_h2t_ppdu_stats_req')
print(source[:source.index('\n#include <dev/ic/qwxvar.h>')] + '\n#include <dev/ic/qwxvar.h>')
print('''
int qwx_ce_per_engine_service(struct qwx_softc *, uint16_t);
void qwx_htc_prepare_tx_mbuf(struct qwx_htc_ep *, struct mbuf *);
int qwx_ce_send(struct qwx_softc *, struct mbuf *, uint8_t, uint16_t);
struct qwx_tx_data *qwx_ce_completed_send_next(struct qwx_ce_pipe *);
void qwx_ce_poll_send_completed(struct qwx_softc *, uint8_t);
void qwx_ce_stop_shadow_timers(struct qwx_softc *);
''')
for name in names:
    start = source.index('\n' + name + '(')
    start = source.rfind('\n', 0, start) + 1
    end = source.index('\n}\n', start) + 3
    print(source[start:end])

pci = pathlib.Path(sys.argv[1]).parents[1] / 'pci/if_qwx_pci.c'
source = pci.read_text()
for name in ('qwx_pcic_ce_irq_enable', 'qwx_pcic_ce_irq_disable'):
    start = source.index('\n' + name + '(')
    start = source.rfind('\n', 0, start) + 1
    end = source.index('\n}\n', start) + 3
    print(source[start:end])
