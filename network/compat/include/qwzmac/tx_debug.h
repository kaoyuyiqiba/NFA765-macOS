/* Targeted TX integrity and payload/ACK completion observations. GPL-2.0-only. */
#ifndef QWZMAC_TX_DEBUG_H
#define QWZMAC_TX_DEBUG_H
#include <stdint.h>
struct mbuf;
struct bus_dmamap;
struct qwzmac_flow_diagnostics;
#ifdef __cplusplus
extern "C" {
#endif
void qwzmac_tx_debug_config(int, uint32_t, unsigned);
void qwzmac_tx_debug_completion(struct qwzmac_flow_diagnostics *,struct bus_dmamap *,struct mbuf *,unsigned,unsigned,uint64_t);
#ifdef __cplusplus
}
#endif
#endif
