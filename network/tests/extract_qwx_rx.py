"""Select unchanged production RX entry points; substitute only HAL hardware IO."""
import pathlib,sys
source=pathlib.Path(sys.argv[1]).read_text()
print(source[:source.index('\n#include <dev/ic/qwxvar.h>')]+'\n#include <dev/ic/qwxvar.h>')
print('''
void qwx_hal_srng_access_begin(struct qwx_softc *, struct hal_srng *);
void qwx_hal_srng_access_end(struct qwx_softc *, struct hal_srng *);
uint32_t *qwx_hal_srng_src_peek(struct qwx_softc *, struct hal_srng *);
uint32_t *qwx_hal_srng_src_get_next_entry(struct qwx_softc *, struct hal_srng *);
uint32_t qwx_hal_srng_src_num_free(struct qwx_softc *, struct hal_srng *, int);
''')
for name in ('qwx_next_free_rxbuf_idx','qwx_dp_rxdma_ring_ready',
             'qwx_hal_rx_buf_addr_info_set','qwx_hal_rx_buf_addr_info_get',
             'qwx_dp_rxbufs_replenish','qwx_dp_rx_alloc_mon_status_buf',
             'qwx_dp_rx_reap_mon_status_ring','qwx_dp_rxdma_buf_ring_free'):
 start=source.index('\n'+name+'(')
 start=source.rfind('\n',0,start)+1
 # Preserve the static storage qualifier on the readiness helper too.
 if source[:start].endswith('static int\n'):
  start-=len('static int\n')
 end=source.index('\n}\n',start)+3
 print(source[start:end])
