"""Extract the real RX poll; mock HAL access/delivery, preserve budget and ownership."""
import pathlib,sys
s=pathlib.Path(sys.argv[1]).read_text()
print(s[:s.index('\n#include <dev/ic/qwxvar.h>')]+'\n#include <dev/ic/qwxvar.h>')
print('''
#define qwx_hal_srng_access_begin nfa_poll_begin
#define qwx_hal_srng_access_end nfa_poll_end
#define qwx_hal_srng_dst_get_next_entry nfa_poll_next
#define qwx_hal_srng_dst_num_free nfa_poll_available
#define qwx_dp_rx_process_received_packets nfa_poll_deliver
#define qwx_dp_rxbufs_replenish nfa_poll_refill
void nfa_poll_begin(struct qwx_softc *,struct hal_srng *);
void nfa_poll_end(struct qwx_softc *,struct hal_srng *);
uint32_t *nfa_poll_next(struct qwx_softc *,struct hal_srng *);
uint32_t nfa_poll_available(struct qwx_softc *,struct hal_srng *,int);
void nfa_poll_deliver(struct qwx_softc *,struct qwx_rx_msdu_list *,int);
int nfa_poll_refill(struct qwx_softc *,int,struct dp_rxdma_ring *,int,int);
''')
a=s.index('\nqwx_dp_process_rx(');b=s.index('\n}\n',a)+3
print('int'+s[a:b])
