/* Userspace SAE worker, independent of IOKit. BSD-3-Clause (auth/LICENSE). */
#ifndef NFA_AUTH_WORKER_H
#define NFA_AUTH_WORKER_H
#include "nfa_auth_wire.h"
#include "nfa_sae.h"
struct nfa_auth_worker {
    struct nfa_sae_session *session;
    uint64_t generation, event_id, deadline_ms, last_clock;
    struct nfa_auth_identity identity;
    void *cookie;
    /* Synchronous calls: caller must not retain pointers or reenter worker. */
    int (*tx)(void *, const struct nfa_auth_tx *);
    int (*complete)(void *, const struct nfa_auth_completion *);
};
/* Supply a zero-initialized worker; reinitializing a live session is rejected. */
int nfa_auth_worker_init(struct nfa_auth_worker *, void *cookie,
    int (*tx)(void *, const struct nfa_auth_tx *),
    int (*complete)(void *, const struct nfa_auth_completion *));
/* Consumes and wipes the entire mutable event, including on every error path. */
int nfa_auth_worker_event(struct nfa_auth_worker *, struct nfa_auth_event *, uint64_t now_ms);
int nfa_auth_worker_tick(struct nfa_auth_worker *, uint64_t now_ms);
void nfa_auth_worker_destroy(struct nfa_auth_worker *);
#endif
