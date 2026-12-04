/* Serialized kernel-owned SAE mailbox. BSD-3-Clause (auth/LICENSE).
 * The caller holds a dedicated sleepable lock; no callbacks or allocation.
 * Owner IDs are private kernel cookies and must never be returned to userspace.
 */
#ifndef NFA_AUTH_BROKER_H
#define NFA_AUTH_BROKER_H
#include "nfa_auth_wire.h"
#ifdef __cplusplus
extern "C" {
#endif
#define NFA_AUTH_QUEUE 8U
enum nfa_auth_phase { NFA_AUTH_IDLE, NFA_AUTH_PENDING, NFA_AUTH_ACTIVE, NFA_AUTH_WAIT_TX, NFA_AUTH_DONE };
enum nfa_auth_error {
    NFA_AUTH_OK, NFA_AUTH_BAD_ARGUMENT, NFA_AUTH_DISABLED, NFA_AUTH_BUSY,
    NFA_AUTH_NOT_OWNER, NFA_AUTH_AGAIN, NFA_AUTH_STALE, NFA_AUTH_EXPIRED
};
struct nfa_auth_result {
    uint64_t generation;
    struct nfa_auth_identity identity;
    uint8_t pmk[32], pmkid[16];
};
struct nfa_auth_broker {
    uint64_t owner, generation, deadline_ms, last_clock, next_event;
    uint64_t started, cancelled, completed, stale, overflow;
    uint32_t enabled, phase, reason, head, count, tx_count;
    uint32_t commit_sent, confirm_sent, commit_submitted, confirm_submitted;
    uint32_t peer_commit, peer_confirm, tx_pending, tx_inflight, flight_ticket;
    struct nfa_auth_identity identity;
    struct nfa_auth_event queue[NFA_AUTH_QUEUE];
    struct nfa_auth_tx tx, flight;
    struct nfa_auth_result result;
};
void nfa_auth_broker_init(struct nfa_auth_broker *, int enabled);
int nfa_auth_broker_claim(struct nfa_auth_broker *, uint64_t owner);
void nfa_auth_broker_release(struct nfa_auth_broker *, uint64_t owner);
void nfa_auth_broker_cancel(struct nfa_auth_broker *, unsigned reason);
void nfa_auth_broker_stop(struct nfa_auth_broker *);
void nfa_auth_broker_status(struct nfa_auth_broker *, uint64_t now_ms,
    struct nfa_auth_status *);
/* Begin is KERNEL ONLY. Caller has checked BSS, client regulatory permission
 * and radio readiness. This function wipes the supplied password on all paths.
 * generation is assigned here, not accepted from a userspace caller. */
int nfa_auth_broker_begin(struct nfa_auth_broker *, const struct nfa_auth_identity *,
    uint8_t *password, size_t password_len, uint64_t now_ms, uint64_t *generation);
int nfa_auth_broker_next(struct nfa_auth_broker *, uint64_t owner, uint64_t now_ms,
    struct nfa_auth_event *);
/* RX is KERNEL ONLY. Header addresses/frequency must be from actual RX. */
int nfa_auth_broker_rx(struct nfa_auth_broker *, uint64_t generation,
    uint16_t frequency_mhz, const uint8_t receiver[6], const uint8_t transmitter[6],
    const uint8_t bssid[6], const uint8_t *body, size_t len, uint64_t now_ms);
int nfa_auth_broker_tx(struct nfa_auth_broker *, uint64_t owner,
    const struct nfa_auth_tx *, uint64_t now_ms);
/* Only the radio path can consume a pending frame; no frame injection ioctl.
 * One queued and one in-flight frame, each with a generation-bound ticket.
 * Taking a frame is not a completion; submission failures and WMI completion
 * results must go through tx_status. Keys remain unavailable until completion. */
int nfa_auth_broker_take_tx(struct nfa_auth_broker *, uint64_t generation,
    uint64_t now_ms, struct nfa_auth_tx *, uint32_t *ticket);
int nfa_auth_broker_tx_status(struct nfa_auth_broker *, uint64_t generation,
    uint32_t ticket, int success, uint64_t now_ms);
int nfa_auth_broker_complete(struct nfa_auth_broker *, uint64_t owner,
    const struct nfa_auth_completion *, uint64_t now_ms);
/* Bound to the caller's original BSSID/frequency as well as generation. */
int nfa_auth_broker_take_result(struct nfa_auth_broker *, uint64_t generation,
    const struct nfa_auth_identity *, uint64_t now_ms, struct nfa_auth_result *);
#ifdef __cplusplus
}
#endif
#endif
