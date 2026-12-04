/* Bounded, read-only TCP data TX lifecycle trace. GPL-2.0-only. */
#ifndef QWZMAC_TX_TRACE_H
#define QWZMAC_TX_TRACE_H
#include <stdint.h>
#define QWZ_IOCTL_TX_TRACE 0x51575a05u
#define QWZMAC_TX_TRACE_VERSION 1u
#define QWZMAC_TX_TRACE_CAPACITY 512u
#define QWZMAC_TX_TRACE_PAGE 16u
/* Stages: dequeue before encap, encap done, submitted, completed, failed. */
enum { QWZ_TX_PRE=1,QWZ_TX_ENCAP,QWZ_TX_SUBMIT,QWZ_TX_COMPLETE,QWZ_TX_FAILED };
enum { QWZ_TX_BAD_IP_PRE=1,QWZ_TX_BAD_TCP_PRE=2,QWZ_TX_BAD_IP_POST=4,
 QWZ_TX_BAD_TCP_POST=8,QWZ_TX_L3_CHANGED=16,QWZ_TX_POST_UNPARSED=32,
 QWZ_TX_L2_CHANGED=64,QWZ_TX_DMA_CHANGED=128,QWZ_TX_DMA_UNCHECKED=256 };
struct qwzmac_tx_stamp {
 uint64_t packet_id,dequeue_ns,submit_ns,complete_ns,l3_hash_pre,l3_hash_post;
 uint32_t local_ip,peer_ip,seq,ack,tsval,tsecr,desc_id,ppdu_id,rate_stats;
 uint32_t tcl_info[5];
 uint32_t integrity,error;
 uint16_t local_port,peer_port,ip_id,ip_len,payload,seq80211,fc,hw_peer;
 uint8_t hw_tid,hw_flags;
 uint8_t stage,tid,ring,source,status,tries,first_msdu,reserved;
};
struct qwzmac_tx_event { uint64_t event_id; struct qwzmac_tx_stamp packet; };
struct qwzmac_tx_trace {
 uint32_t enabled,peer_ip,peer_port,reserved;
 uint64_t packets,events,encap_checks,encap_mismatches,parse_failures;
 struct qwzmac_tx_event ring[QWZMAC_TX_TRACE_CAPACITY];
};
/* Fixed page stays below IOKit's inline structure limit; never on kernel stack. */
struct qwzmac_tx_trace_page {
 uint32_t version,size,enabled,capacity,count,reserved;
 uint64_t sample_ns,oldest_event,newest_event,next_event,missed_events;
 uint64_t packets,events,encap_checks,encap_mismatches,parse_failures;
 struct qwzmac_tx_event records[QWZMAC_TX_TRACE_PAGE];
};
struct mbuf;struct hal_tx_status;
#ifdef __cplusplus
extern "C" {
#endif
void qwzmac_tx_trace_config(int,uint32_t,unsigned);
void qwzmac_tx_trace_init(struct qwzmac_tx_trace *);
void qwzmac_tx_trace_prepare(struct qwzmac_tx_trace *,struct mbuf *,struct qwzmac_tx_stamp *,uint64_t);
void qwzmac_tx_trace_encap(struct qwzmac_tx_trace *,struct mbuf *,struct qwzmac_tx_stamp *);
void qwzmac_tx_trace_submit(struct qwzmac_tx_trace *,struct qwzmac_tx_stamp *,unsigned,unsigned,unsigned,const uint32_t *,uint64_t);
void qwzmac_tx_trace_complete(struct qwzmac_tx_trace *,struct qwzmac_tx_stamp *,const struct hal_tx_status *,uint64_t,unsigned);
void qwzmac_tx_trace_failure(struct qwzmac_tx_trace *,struct qwzmac_tx_stamp *,unsigned);
void qwzmac_tx_trace_read_page(const struct qwzmac_tx_trace *,uint64_t,struct qwzmac_tx_trace_page *,uint64_t);
int qwzmac_qwz_tx_trace(void *,uint64_t,struct qwzmac_tx_trace_page *);
#ifdef __cplusplus
}
#endif
#endif
