/* NFA765 userspace SAE/H2E engine. BSD-3-Clause (auth/LICENSE).
 * Opaque sessions own all secret state. No IOKit or radio access in this API.
 * Each session is single-threaded; the caller serializes access and supplies
 * a monotonic millisecond clock and the transmitter address of received frames.
 */
#ifndef NFA_SAE_H
#define NFA_SAE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NFA_SAE_MAX_BODY 512
#define NFA_SAE_MAX_PASSWORD 128
struct nfa_sae_session;
struct nfa_sae_config {
    uint8_t own[6], peer[6], ssid[32];
    size_t ssid_len;
    uint64_t generation; /* nonzero; caller binds this to its join operation */
};
struct nfa_sae_frame {
    size_t len;
    uint8_t body[NFA_SAE_MAX_BODY]; /* algorithm, transaction, status, payload */
};
struct nfa_sae_keys { uint8_t pmk[32], pmkid[16]; };
enum nfa_sae_result {
    NFA_SAE_ERROR = -1, NFA_SAE_IGNORE = 0,
    NFA_SAE_SEND = 1, NFA_SAE_ACCEPTED = 2
};
/* H2E, group 19, AKM SAE only. Password storage is wiped on EVERY return.
 * *out_session must initially be NULL; never overwrite a live owner. */
int nfa_sae_start(const struct nfa_sae_config *, uint8_t *password,
    size_t password_len, uint64_t now_ms, struct nfa_sae_session **out_session,
    struct nfa_sae_frame *out);
int nfa_sae_receive(struct nfa_sae_session *, uint64_t generation,
    const uint8_t transmitter[6], const uint8_t *body, size_t len,
    uint64_t now_ms, struct nfa_sae_frame *out);
/* At most three retries, >=500 ms apart, within the original 5 second
 * deadline. Retransmit cached Commit/Confirm; do not generate new scalars. */
int nfa_sae_retry(struct nfa_sae_session *, uint64_t generation,
    uint64_t now_ms, struct nfa_sae_frame *out);
/* Keys are available ONCE and only after a verified peer Confirm. */
int nfa_sae_take_keys(struct nfa_sae_session *, uint64_t generation,
    uint64_t now_ms, struct nfa_sae_keys *out);
void nfa_sae_destroy(struct nfa_sae_session *);
#ifdef __cplusplus
}
#endif
#endif
