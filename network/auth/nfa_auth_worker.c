/* Userspace lifecycle around the hostap SAE core. BSD-3-Clause. */
#include "nfa_auth_worker.h"
#include <string.h>

static void clear_session(struct nfa_auth_worker *w)
{
    nfa_sae_destroy(w->session); w->session = NULL;
    nfa_auth_wipe(&w->identity, sizeof(w->identity));
    w->deadline_ms = w->last_clock = 0;
    /* Keep generation/event watermark: old STARTs cannot resurrect a join. */
}
static int finish(struct nfa_auth_worker *w, unsigned success, uint64_t now)
{
    struct nfa_auth_completion c = {0};
    struct nfa_sae_keys keys = {0};
    c.version = NFA_AUTH_VERSION; c.size = sizeof(c); c.generation = w->generation;
    if (success && nfa_sae_take_keys(w->session, w->generation, now, &keys) != NFA_SAE_ACCEPTED)
        success = 0;
    if (success) { c.success = 1; memcpy(c.pmk, keys.pmk, 32); memcpy(c.pmkid, keys.pmkid, 16); }
    nfa_auth_wipe(&keys, sizeof(keys));
    clear_session(w);
    int rc = w->complete(w->cookie, &c);
    nfa_auth_wipe(&c, sizeof(c));
    return rc || !success ? -1 : 0;
}
static int send_frame(struct nfa_auth_worker *w, const struct nfa_sae_frame *frame)
{
    if (!frame->len || frame->len > NFA_AUTH_MAX_BODY) return finish(w, 0, 0);
    struct nfa_auth_tx tx = {0};
    tx.version = NFA_AUTH_VERSION; tx.size = sizeof(tx); tx.generation = w->generation;
    tx.frequency_mhz = w->identity.frequency_mhz; tx.body_len = (uint16_t)frame->len;
    memcpy(tx.body, frame->body, frame->len);
    int rc = w->tx(w->cookie, &tx);
    nfa_auth_wipe(&tx, sizeof(tx));
    if (rc) return finish(w, 0, 0);
    return 0;
}
int nfa_auth_worker_init(struct nfa_auth_worker *w, void *cookie,
    int (*tx)(void *, const struct nfa_auth_tx *),
    int (*complete)(void *, const struct nfa_auth_completion *))
{
    if (!w || !tx || !complete || w->session) return -1;
    memset(w, 0, sizeof(*w)); w->cookie = cookie; w->tx = tx; w->complete = complete;
    return 0;
}
static int clock_ok(struct nfa_auth_worker *w, uint64_t now)
{
    if (now < w->last_clock || now >= w->deadline_ms) return finish(w, 0, now);
    w->last_clock = now; return 0;
}
int nfa_auth_worker_event(struct nfa_auth_worker *w, struct nfa_auth_event *e, uint64_t now)
{
    struct nfa_sae_frame frame = {0};
    int rc = -1;
    if (!e) return -1;
    if (!w || !w->tx || !w->complete || e->version != NFA_AUTH_VERSION ||
        e->size != sizeof(*e) || e->reserved || !e->generation || !e->event_id)
        goto done;
    if (e->kind == NFA_AUTH_START) {
        if (e->generation <= w->generation) { rc = 0; goto done; }
        clear_session(w); w->generation = e->generation; w->event_id = e->event_id;
        w->last_clock = now; w->deadline_ms = e->deadline_ms; w->identity = e->identity;
        unsigned f = e->identity.frequency_mhz;
        if (e->event_id != 1 || e->reason || e->body_len || e->identity.reserved ||
            !e->password_len || e->password_len > NFA_AUTH_MAX_PASSWORD ||
            e->deadline_ms <= now || e->deadline_ms - now > NFA_AUTH_TIMEOUT_MS ||
            !(f == 5935 || (f >= 5955 && f <= 7115 && (f - 5955) % 20 == 0)))
            { rc = finish(w, 0, now); goto done; }
        struct nfa_sae_config cfg = {0};
        memcpy(cfg.own, e->identity.own, 6); memcpy(cfg.peer, e->identity.peer, 6);
        memcpy(cfg.ssid, e->identity.ssid, 32); cfg.ssid_len = e->identity.ssid_len;
        cfg.generation = e->generation;
        rc = nfa_sae_start(&cfg, e->password, e->password_len, now, &w->session, &frame);
        nfa_auth_wipe(&cfg, sizeof(cfg));
        if (rc != NFA_SAE_SEND) { rc = finish(w, 0, now); goto done; }
        rc = send_frame(w, &frame); goto done;
    }
    if (e->generation != w->generation || e->event_id <= w->event_id) { rc = 0; goto done; }
    if (e->kind == NFA_AUTH_CANCEL) {
        w->event_id = e->event_id; clear_session(w); rc = 0; goto done;
    }
    if (!w->session) { rc = 0; goto done; }
    if (e->kind != NFA_AUTH_RX || e->event_id != w->event_id + 1 || e->password_len ||
        e->reason || e->deadline_ms != w->deadline_ms ||
        memcmp(&e->identity, &w->identity, sizeof(w->identity)) ||
        e->body_len < 6 || e->body_len > NFA_AUTH_MAX_BODY)
        { rc = finish(w, 0, now); goto done; }
    w->event_id = e->event_id;
    if (clock_ok(w, now)) goto done;
    rc = nfa_sae_receive(w->session, w->generation, e->identity.peer,
        e->body, e->body_len, now, &frame);
    if (rc == NFA_SAE_SEND) rc = send_frame(w, &frame);
    else if (rc == NFA_SAE_ACCEPTED) rc = finish(w, 1, now);
    else if (rc == NFA_SAE_IGNORE) rc = 0;
    else rc = finish(w, 0, now);
done:
    nfa_auth_wipe(&frame, sizeof(frame)); nfa_auth_wipe(e, sizeof(*e));
    return rc;
}
int nfa_auth_worker_tick(struct nfa_auth_worker *w, uint64_t now)
{
    if (!w || !w->tx || !w->complete) return -1;
    if (!w->session) return 0;
    if (clock_ok(w, now)) return -1;
    struct nfa_sae_frame frame = {0};
    int rc = nfa_sae_retry(w->session, w->generation, now, &frame);
    if (rc == NFA_SAE_SEND) rc = send_frame(w, &frame);
    else if (rc == NFA_SAE_IGNORE) rc = 0;
    else rc = finish(w, 0, now);
    nfa_auth_wipe(&frame, sizeof(frame)); return rc;
}
void nfa_auth_worker_destroy(struct nfa_auth_worker *w)
{
    if (!w) return;
    clear_session(w); nfa_auth_wipe(w, sizeof(*w));
}
