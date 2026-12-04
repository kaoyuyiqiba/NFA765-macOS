/* SAE management MPDU boundary. BSD-3-Clause (auth/LICENSE).
 * No radio or regulatory operations; callers still need an authorized channel.
 */
#ifndef NFA_AUTH_MGMT_H
#define NFA_AUTH_MGMT_H
#include "nfa_auth_broker.h"
#ifdef __cplusplus
extern "C" {
#endif
struct nfa_auth_mpdu { uint16_t len; uint8_t bytes[24 + NFA_AUTH_MAX_BODY]; };
/* STA->AP authentication frame, no FCS, no fragmentation/HT Control/PMF bit.
 * sequence is the 12-bit 802.11 sequence, not the SAE auth transaction. */
int nfa_auth_mgmt_build(const struct nfa_auth_identity *, const struct nfa_auth_tx *,
    unsigned sequence, struct nfa_auth_mpdu *);
/* Actual AP->STA frame plus the hardware-reported frequency; no FCS.
 * Never derive the band from a channel number shared with 2.4/5 GHz. */
int nfa_auth_broker_rx_mpdu(struct nfa_auth_broker *, uint64_t generation,
    uint16_t frequency_mhz, const uint8_t *mpdu, size_t len, uint64_t now_ms);
#ifdef __cplusplus
}
#endif
#endif
