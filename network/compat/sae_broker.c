/* Kernel SAE mailbox; BSD-3-Clause (auth/LICENSE). Also built in host tests. */
#include "../auth/nfa_auth_broker.h"
#if defined(_KERNEL)
#include <sys/systm.h>
#else
#include <string.h>
#endif

static int address(const uint8_t a[6])
{
    unsigned any = 0;
    for (unsigned i = 0; i < 6; ++i) any |= a[i];
    return any && !(a[0] & 1);
}
static int identity_valid(const struct nfa_auth_identity *id)
{
    if (!id || id->reserved || !id->ssid_len || id->ssid_len > 32 ||
        !address(id->own) || !address(id->peer) || !memcmp(id->own, id->peer, 6)) return 0;
    unsigned f = id->frequency_mhz;
    return f == 5935 || (f >= 5955 && f <= 7115 && (f - 5955) % 20 == 0);
}
static unsigned le16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static void clear_exchange(struct nfa_auth_broker *b)
{
    nfa_auth_wipe(&b->identity, sizeof(b->identity));
    nfa_auth_wipe(b->queue, sizeof(b->queue));
    nfa_auth_wipe(&b->tx, sizeof(b->tx));
    nfa_auth_wipe(&b->flight, sizeof(b->flight));
    nfa_auth_wipe(&b->result, sizeof(b->result));
    b->deadline_ms = b->last_clock = b->next_event = 0;
    b->head = b->count = b->tx_count = b->tx_pending = b->tx_inflight = b->flight_ticket = 0;
    b->commit_sent = b->confirm_sent = b->peer_commit = b->peer_confirm = 0;
    b->commit_submitted = b->confirm_submitted = 0;
    b->phase = NFA_AUTH_IDLE;
}
static struct nfa_auth_event *event(struct nfa_auth_broker *b, unsigned kind)
{
    struct nfa_auth_event *e = &b->queue[(b->head + b->count++) % NFA_AUTH_QUEUE];
    memset(e, 0, sizeof(*e));
    e->version = NFA_AUTH_VERSION; e->size = sizeof(*e); e->kind = kind;
    e->generation = b->generation; e->event_id = ++b->next_event;
    e->deadline_ms = b->deadline_ms; e->identity = b->identity;
    return e;
}
void nfa_auth_broker_init(struct nfa_auth_broker *b, int enabled)
{ memset(b, 0, sizeof(*b)); b->enabled = !!enabled; }
int nfa_auth_broker_claim(struct nfa_auth_broker *b, uint64_t owner)
{
    if (!owner) return NFA_AUTH_BAD_ARGUMENT;
    if (!b->enabled) return NFA_AUTH_DISABLED;
    if (b->owner && b->owner != owner) return NFA_AUTH_BUSY;
    b->owner = owner; return NFA_AUTH_OK;
}
void nfa_auth_broker_cancel(struct nfa_auth_broker *b, unsigned reason)
{
    if (b->phase == NFA_AUTH_IDLE) return;
    uint64_t next = b->next_event;
    clear_exchange(b);
    b->next_event = next;
    b->reason = reason; ++b->cancelled;
    if (b->owner) event(b, NFA_AUTH_CANCEL)->reason = reason;
}
void nfa_auth_broker_release(struct nfa_auth_broker *b, uint64_t owner)
{
    if (!owner || b->owner != owner) return;
    nfa_auth_broker_cancel(b, NFA_AUTH_REASON_OWNER);
    clear_exchange(b); b->owner = 0;
}
void nfa_auth_broker_stop(struct nfa_auth_broker *b)
{
    nfa_auth_broker_cancel(b, NFA_AUTH_REASON_STOP);
    clear_exchange(b); b->owner = b->enabled = 0;
}
static int broker_check_time(struct nfa_auth_broker *b, uint64_t now)
{
    if (b->phase == NFA_AUTH_IDLE) return NFA_AUTH_OK;
    unsigned reason = now < b->last_clock ? NFA_AUTH_REASON_CLOCK :
        (now >= b->deadline_ms ? NFA_AUTH_REASON_TIMEOUT : NFA_AUTH_REASON_NONE);
    if (reason) { nfa_auth_broker_cancel(b, reason); return NFA_AUTH_EXPIRED; }
    b->last_clock = now; return NFA_AUTH_OK;
}
void nfa_auth_broker_status(struct nfa_auth_broker *b, uint64_t now,
    struct nfa_auth_status *out)
{
    (void)broker_check_time(b, now); memset(out, 0, sizeof(*out));
    out->version = NFA_AUTH_VERSION; out->size = sizeof(*out);
    out->features = b->enabled ? NFA_AUTH_FEATURE_ENABLED : 0;
    out->phase = b->phase; out->generation = b->generation;
    out->started = b->started; out->cancelled = b->cancelled;
    out->completed = b->completed; out->stale = b->stale; out->overflow = b->overflow;
    out->owner_present = !!b->owner; out->reason = b->reason;
}
int nfa_auth_broker_begin(struct nfa_auth_broker *b, const struct nfa_auth_identity *id,
    uint8_t *password, size_t len, uint64_t now, uint64_t *generation)
{
    int rc = NFA_AUTH_BAD_ARGUMENT;
    if (generation) *generation = 0;
    if (!generation || !password || !len || len > NFA_AUTH_MAX_PASSWORD ||
        !identity_valid(id) || now > UINT64_MAX - NFA_AUTH_TIMEOUT_MS) goto done;
    if (!b->enabled) { rc = NFA_AUTH_DISABLED; goto done; }
    if (!b->owner) { rc = NFA_AUTH_NOT_OWNER; goto done; }
    (void)broker_check_time(b, now);
    if (b->phase != NFA_AUTH_IDLE) { rc = NFA_AUTH_BUSY; goto done; }
    if (b->generation == UINT64_MAX) goto done; /* never wrap into a stale ID */
    clear_exchange(b); ++b->generation; ++b->started; b->reason = NFA_AUTH_REASON_NONE;
    b->identity = *id; b->last_clock = now; b->deadline_ms = now + NFA_AUTH_TIMEOUT_MS;
    struct nfa_auth_event *e = event(b, NFA_AUTH_START);
    e->password_len = (uint16_t)len; memcpy(e->password, password, len);
    b->phase = NFA_AUTH_PENDING; *generation = b->generation; rc = NFA_AUTH_OK;
done:
    if (password) nfa_auth_wipe(password, len);
    return rc;
}
static int owned(struct nfa_auth_broker *b, uint64_t owner)
{ return owner && b->owner == owner ? NFA_AUTH_OK : NFA_AUTH_NOT_OWNER; }
static int active(struct nfa_auth_broker *b, uint64_t generation, uint64_t now)
{
    if (!generation || b->generation != generation || b->phase == NFA_AUTH_IDLE) {
        ++b->stale; return NFA_AUTH_STALE;
    }
    return broker_check_time(b, now);
}
int nfa_auth_broker_next(struct nfa_auth_broker *b, uint64_t owner, uint64_t now,
    struct nfa_auth_event *out)
{
    memset(out, 0, sizeof(*out));
    int rc = owned(b, owner); if (rc) return rc;
    (void)broker_check_time(b, now);
    if (!b->count) return NFA_AUTH_AGAIN;
    struct nfa_auth_event *e = &b->queue[b->head];
    *out = *e; nfa_auth_wipe(e, sizeof(*e));
    b->head = (b->head + 1) % NFA_AUTH_QUEUE; --b->count;
    if (out->kind == NFA_AUTH_START) b->phase = NFA_AUTH_ACTIVE;
    return NFA_AUTH_OK;
}
int nfa_auth_broker_rx(struct nfa_auth_broker *b, uint64_t generation,
    uint16_t frequency, const uint8_t receiver[6], const uint8_t transmitter[6],
    const uint8_t bssid[6], const uint8_t *body, size_t len, uint64_t now)
{
    /* Unrelated frames must not advance this exchange's clock or cancel it. */
    if (!receiver || !transmitter || !bssid || !body || len < 6 || len > NFA_AUTH_MAX_BODY ||
        frequency != b->identity.frequency_mhz || memcmp(receiver, b->identity.own, 6) ||
        memcmp(transmitter, b->identity.peer, 6) || memcmp(bssid, b->identity.peer, 6) ||
        le16(body) != 3 || (le16(body + 2) != 1 && le16(body + 2) != 2))
        return NFA_AUTH_BAD_ARGUMENT;
    int rc = active(b, generation, now); if (rc) return rc;
    if (b->phase != NFA_AUTH_ACTIVE || !b->commit_submitted) return NFA_AUTH_BUSY;
    if (b->count == NFA_AUTH_QUEUE) {
        ++b->overflow; nfa_auth_broker_cancel(b, NFA_AUTH_REASON_OVERFLOW);
        return NFA_AUTH_BUSY;
    }
    struct nfa_auth_event *e = event(b, NFA_AUTH_RX);
    e->body_len = (uint16_t)len; memcpy(e->body, body, len);
    if (le16(body + 2) == 1 && le16(body + 4) == 126 && len >= 104) b->peer_commit = 1;
    /* AP Confirm may race ahead of consumption of our queued Confirm.
     * Crypto validation belongs to the worker; completion still requires
     * both our transmitted Confirm and a validated peer Confirm. */
    if (le16(body + 2) == 2 && !le16(body + 4) && len == 40) b->peer_confirm = 1;
    return NFA_AUTH_OK;
}
int nfa_auth_broker_tx(struct nfa_auth_broker *b, uint64_t owner,
    const struct nfa_auth_tx *in, uint64_t now)
{
    int rc = owned(b, owner); if (rc) return rc;
    if (!in || in->version != NFA_AUTH_VERSION || in->size != sizeof(*in) ||
        in->reserved || in->body_len < 6 || in->body_len > NFA_AUTH_MAX_BODY)
        return NFA_AUTH_BAD_ARGUMENT;
    rc = active(b, in->generation, now); if (rc) return rc;
    if (in->frequency_mhz != b->identity.frequency_mhz || le16(in->body) != 3)
        return NFA_AUTH_BAD_ARGUMENT;
    unsigned seq = le16(in->body + 2), status = le16(in->body + 4);
    if ((seq == 1 && (status != 126 || in->body_len < 104 || le16(in->body + 6) != 19)) ||
        (seq == 2 && (status || in->body_len != 40 || !b->peer_commit)) ||
        (seq != 1 && seq != 2)) return NFA_AUTH_BAD_ARGUMENT;
    if (b->phase != NFA_AUTH_ACTIVE || b->tx_pending) return NFA_AUTH_BUSY;
    if (b->tx_count >= 12) {
        nfa_auth_broker_cancel(b, NFA_AUTH_REASON_OVERFLOW); return NFA_AUTH_BUSY;
    }
    memset(&b->tx, 0, sizeof(b->tx));
    b->tx.version = NFA_AUTH_VERSION; b->tx.size = sizeof(b->tx);
    b->tx.generation = in->generation; b->tx.frequency_mhz = in->frequency_mhz;
    b->tx.body_len = in->body_len; memcpy(b->tx.body, in->body, in->body_len);
    b->tx_pending = 1; ++b->tx_count;
    return NFA_AUTH_OK;
}
int nfa_auth_broker_take_tx(struct nfa_auth_broker *b, uint64_t generation,
    uint64_t now, struct nfa_auth_tx *out, uint32_t *ticket)
{
    memset(out, 0, sizeof(*out));
    if (!ticket) return NFA_AUTH_BAD_ARGUMENT;
    *ticket = 0;
    int rc = active(b, generation, now); if (rc) return rc;
    if (b->tx_inflight) return NFA_AUTH_BUSY;
    if (!b->tx_pending) return NFA_AUTH_AGAIN;
    *out = b->flight = b->tx;
    b->flight_ticket = b->tx_count; *ticket = b->flight_ticket;
    b->tx_inflight = 1; b->tx_pending = 0; nfa_auth_wipe(&b->tx, sizeof(b->tx));
    if (le16(out->body + 2) == 1) b->commit_submitted = 1;
    else b->confirm_submitted = 1;
    return NFA_AUTH_OK;
}
static void result_ready(struct nfa_auth_broker *b)
{
    if (b->phase == NFA_AUTH_WAIT_TX && b->commit_sent && b->confirm_sent &&
        !b->tx_pending && !b->tx_inflight) {
        b->phase = NFA_AUTH_DONE; ++b->completed;
    }
}
int nfa_auth_broker_tx_status(struct nfa_auth_broker *b, uint64_t generation,
    uint32_t ticket, int success, uint64_t now)
{
    /* A late WMI completion must not change a newer join's clock or state. */
    if (!generation || generation != b->generation || !b->tx_inflight ||
        !ticket || ticket != b->flight_ticket) { ++b->stale; return NFA_AUTH_STALE; }
    int rc = active(b, generation, now); if (rc) return rc;
    if (!success) {
        nfa_auth_broker_cancel(b, NFA_AUTH_REASON_TX_FAILED); return NFA_AUTH_OK;
    }
    if (le16(b->flight.body + 2) == 1) b->commit_sent = 1;
    else b->confirm_sent = 1;
    nfa_auth_wipe(&b->flight, sizeof(b->flight)); b->tx_inflight = b->flight_ticket = 0;
    result_ready(b);
    return NFA_AUTH_OK;
}
int nfa_auth_broker_complete(struct nfa_auth_broker *b, uint64_t owner,
    const struct nfa_auth_completion *in, uint64_t now)
{
    int rc = owned(b, owner); if (rc) return rc;
    if (!in || in->version != NFA_AUTH_VERSION || in->size != sizeof(*in) ||
        in->reserved || in->success > 1) return NFA_AUTH_BAD_ARGUMENT;
    rc = active(b, in->generation, now); if (rc) return rc;
    if (b->phase != NFA_AUTH_ACTIVE) return NFA_AUTH_BUSY;
    if (!in->success) { nfa_auth_broker_cancel(b, NFA_AUTH_REASON_FAILED); return NFA_AUTH_OK; }
    int queued_confirm = b->tx_pending && le16(b->tx.body + 2) == 2;
    int flight_confirm = b->tx_inflight && le16(b->flight.body + 2) == 2;
    if (!b->commit_submitted || (!b->confirm_submitted && !queued_confirm) ||
        (b->tx_pending && !queued_confirm) || !b->peer_commit || !b->peer_confirm)
        return NFA_AUTH_BAD_ARGUMENT;
    if (b->tx_inflight && !flight_confirm && !queued_confirm && !b->confirm_sent)
        return NFA_AUTH_BAD_ARGUMENT;
    b->result.generation = b->generation; b->result.identity = b->identity;
    memcpy(b->result.pmk, in->pmk, 32); memcpy(b->result.pmkid, in->pmkid, 16);
    nfa_auth_wipe(b->queue, sizeof(b->queue)); b->count = b->head = 0;
    /* Do not release the result until the queued local Confirm is consumed
     * by the radio path. AP Confirm may already be in the RX event queue. */
    b->phase = NFA_AUTH_WAIT_TX;
    result_ready(b); return NFA_AUTH_OK;
}
int nfa_auth_broker_take_result(struct nfa_auth_broker *b, uint64_t generation,
    const struct nfa_auth_identity *id, uint64_t now, struct nfa_auth_result *out)
{
    memset(out, 0, sizeof(*out));
    int rc = active(b, generation, now); if (rc) return rc;
    if (!id || memcmp(id, &b->identity, sizeof(*id))) return NFA_AUTH_BAD_ARGUMENT;
    if (b->phase != NFA_AUTH_DONE) return NFA_AUTH_AGAIN;
    *out = b->result; clear_exchange(b); return NFA_AUTH_OK;
}
