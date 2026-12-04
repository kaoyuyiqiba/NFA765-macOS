/* Read-only cumulative data-path observations, independent of PHY ABI v2.
 * GPL-2.0-only. */
#ifndef QWZMAC_FLOW_DIAG_H
#define QWZMAC_FLOW_DIAG_H
#include <stdint.h>
#define QWZ_IOCTL_FLOW_DIAGNOSTICS 0x51575a03u
#define QWZMAC_FLOW_DIAG_VERSION 6
#define QWZ_IOCTL_RX_POLL_BUDGET 0x51575a04u
struct qwzmac_flow_diagnostics {
    uint32_t version, size;
    uint64_t rx_reaped[4], tx_submitted[3], tx_released[3];
    uint64_t rx_bad_cookie, rx_bad_route, rx_process_errors, rx_to_net80211;
    uint64_t rx_reo_errors[32];
    uint64_t rx_hw_dup_validated, rx_same_seq_drops, rx_sw_duplicates;
    uint64_t fifo_drops, output_errors, input_errors;
    uint32_t state, qfull_mask, fifo_len, fifo_maxlen, output_active;
    uint32_t tx_queued[3], tx_ring_size;
    uint64_t rx_budget_yields;
    uint64_t tx_tqm_status[16], tx_htt_status[8];
    /* TQM observations are per MSDU, not distinct on-air MPDUs/PPDUs.
     * WBM has no NSS; never derive a claimed PHY bitrate from these fields. */
    uint64_t tx_tqm_bytes, tx_acked_bytes, tx_retry_msdu, tx_retry_attempts;
    uint64_t tx_try_hist[8], tx_latency_hist[8];
    uint64_t tx_rate_valid, tx_rate_invalid;
    uint64_t tx_pkt_type[8], tx_bw[4], tx_mcs[16], tx_gi[4], tx_tid[17];
    uint64_t tx_latency_max_ns, tx_unknown_completion;
    uint32_t last_tx_rate_raw, last_tx_try, last_tx_peer, last_tx_tid;
    uint32_t rx_poll_budget, init_stage, init_error, init_fail_stage;
    uint64_t init_attempts, init_failures;
    uint64_t dma_alloc_count, dma_alloc_bytes, dma_failures;
    uint64_t dma_last_failed_size, dma_last_failed_alignment;
    uint32_t dma_last_error, reserved;
    /* Last successfully submitted WMI set, BE/BK/VI/VO. No FW ACK exists. */
    uint64_t wmm_updates, wmm_commands, wmm_failures;
    uint32_t wmm_last_error, wmm_source; /* 1 defaults, 2 AP parameters */
    uint32_t wmm_cwmin[4], wmm_cwmax[4], wmm_aifs[4], wmm_txop[4];
    uint32_t wmm_acm[4], wmm_no_ack[4];
    uint64_t tx_bridge_accepted, tx_bridge_retries, tx_bridge_errors;
    uint64_t tx_bridge_bytes, tx_bridge_small;
    uint64_t rx_bridge_packets, rx_bridge_bytes, rx_bridge_small, rx_bridge_errors;
    uint64_t rx_refill_requested, rx_refill_posted, rx_refill_shortfalls;
    /* Class 0 other, 1 test TCP payload, 2 test TCP without payload. */
    uint64_t tx_class_packets[3], tx_class_bytes[3], tx_class_retries[3];
    uint64_t tx_class_latency_max_ns[3], tx_class_latency_hist[24];
    uint64_t tx_class_status[48];
    uint64_t tx_dma_checks, tx_dma_mismatches, tx_dma_unchecked;

};
#ifdef __cplusplus
extern "C" {
#endif
int qwzmac_qwz_flow_diagnostics(void *, struct qwzmac_flow_diagnostics *);
int qwzmac_qwz_set_rx_poll_budget(void *, unsigned);
void qwzmac_dma_diagnostics(struct qwzmac_flow_diagnostics *);
#ifdef __cplusplus
}
#endif
#endif
