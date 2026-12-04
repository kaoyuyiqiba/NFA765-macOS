/* Read-only PHY observations. No passwords, SSIDs, addresses or logging.
 * The snapshot never sends a firmware command or changes interface ownership.
 * GPL-2.0-only. */
#ifndef QWZMAC_PHY_DIAG_H
#define QWZMAC_PHY_DIAG_H
#include <stdint.h>
#define QWZ_IOCTL_PHY_DIAGNOSTICS 0x51575a02u
#define QWZMAC_PHY_DIAG_VERSION 2
#define QWZMAC_PHY_DIAG_RULES 24
struct qwzmac_phy_reg_rule {
    uint32_t start_mhz, end_mhz, max_bw, flags;
};
struct qwzmac_phy_diagnostics {
    uint32_t version, size;
    uint64_t ppdu_messages, ppdu_not_run, ppdu_malformed, ppdu_wrong_pdev;
    uint64_t user_rates, wrong_peer, unsupported_rate, accepted_rates;
    uint64_t recoveries, width_recoveries, width_upgrades_held, beacon_misses;
    uint64_t run_exits, run_entries, last_run_exit_ns;
    uint64_t sample_age_ns, rate_bps;
    uint32_t last_payload_size, last_packet_size, last_tag, last_tlv_size;
    uint32_t last_rate_flags, last_rate_info1, last_peer, expected_peer;
    uint32_t state, pending_state, last_exit_state, last_exit_arg;
    uint32_t channel, planned_width, advertised_width, active_width;
    uint32_t started_mode, started_center_mhz;
    uint32_t local_he_width, ap_he_width, local_vht_caps, ap_vht_caps;
    uint32_t local_rx80, local_tx80, local_rx160, local_tx160;
    uint32_t ap_rx80, ap_tx80, ap_rx160, ap_tx160;
    uint32_t ap_vht_width, ap_vht_center0, ap_vht_center1;
    uint32_t tx_phy, tx_width, tx_mcs, tx_nss, tx_gi_ns, tx_ru_tones;
    uint32_t allowed80_mask, allowed160_mask, max_bw_5ghz, reg_rule_count;
    uint32_t rx_deauth, rx_disassoc, scan_state, scan_active;
    uint64_t state_failures, peer_assoc_sent, peer_assoc_confirmed, last_state_failure_ns;
    uint64_t assoc_fallbacks;
    uint32_t last_failed_state, last_state_errno, last_node_flags;
    uint32_t last_peer_mode, last_peer_nss, last_peer_flags, last_peer_he_mcs_count;
    uint32_t assoc_fallback_width;
    struct qwzmac_phy_reg_rule rules[QWZMAC_PHY_DIAG_RULES];
};
#ifdef __cplusplus
extern "C" {
#endif
int qwzmac_qwz_phy_diagnostics(void *, struct qwzmac_phy_diagnostics *);
#ifdef __cplusplus
}
#endif
#endif
