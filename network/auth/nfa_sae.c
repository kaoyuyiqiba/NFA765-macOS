/* Userspace wrapper around unmodified hostap 2.11 SAE. BSD-3-Clause.
 * See vendor/hostap-source.json and vendor/wpa_supplicant-2.11/README.
 * No fallback to WPA2 or hunting-and-pecking. This is not a radio backend.
 */
#include "includes.h"
#include "common.h"
#include "common/defs.h"
#include "common/ieee802_11_defs.h"
#include "common/sae.h"
#include "utils/wpabuf.h"
#include "nfa_sae.h"

enum phase { FAILED, COMMIT_SENT, CONFIRM_SENT, ACCEPTED, CONSUMED };
struct nfa_sae_session {
    struct sae_data sae;
    enum phase phase;
    uint8_t peer[6];
    uint64_t generation, deadline, last_clock, last_tx;
    unsigned retries, challenges;
    struct nfa_sae_frame last, peer_commit;
};

static void wipe(void *p, size_t n)
{
    volatile uint8_t *v = p;
    while (n--) *v++ = 0;
}
static int address(const uint8_t a[6])
{
    unsigned any = 0;
    for (unsigned i = 0; i < 6; ++i) any |= a[i];
    return any && !(a[0] & 1);
}
static int fail(struct nfa_sae_session *s)
{
    if (s) {
        sae_clear_data(&s->sae);
        wipe(&s->last, sizeof(s->last));
        wipe(&s->peer_commit, sizeof(s->peer_commit));
        s->phase = FAILED;
    }
    return NFA_SAE_ERROR;
}
static int clock_ok(struct nfa_sae_session *s, uint64_t now)
{
    if (now < s->last_clock || now >= s->deadline) return fail(s);
    s->last_clock = now;
    return 0;
}
static void header(struct wpabuf *buf, unsigned seq, unsigned status)
{
    wpabuf_put_le16(buf, WLAN_AUTH_SAE);
    wpabuf_put_le16(buf, seq);
    wpabuf_put_le16(buf, status);
}
static int emit(struct nfa_sae_session *s, struct wpabuf *buf,
    struct nfa_sae_frame *out, uint64_t now)
{
    if (!buf || wpabuf_len(buf) > sizeof(out->body)) {
        wpabuf_free(buf);
        return fail(s);
    }
    out->len = wpabuf_len(buf);
    os_memcpy(out->body, wpabuf_head(buf), out->len);
    s->last = *out;
    s->last_tx = now;
    wpabuf_free(buf);
    return NFA_SAE_SEND;
}
static int commit(struct nfa_sae_session *s, const struct wpabuf *token,
    uint64_t now, struct nfa_sae_frame *out)
{
    struct wpabuf *buf = wpabuf_alloc(NFA_SAE_MAX_BODY);
    if (!buf) return fail(s);
    header(buf, 1, WLAN_STATUS_SAE_HASH_TO_ELEMENT);
    if (sae_write_commit(&s->sae, buf, token, NULL) < 0) {
        wpabuf_free(buf);
        return fail(s);
    }
    s->phase = COMMIT_SENT;
    s->sae.state = SAE_COMMITTED;
    return emit(s, buf, out, now);
}

int nfa_sae_start(const struct nfa_sae_config *cfg, uint8_t *password,
    size_t len, uint64_t now, struct nfa_sae_session **owner,
    struct nfa_sae_frame *out)
{
    struct nfa_sae_session *s = NULL;
    struct sae_pt *pt = NULL;
    int result = NFA_SAE_ERROR;
    int groups[] = {19, 0};
    if (out) os_memset(out, 0, sizeof(*out));
    /* A pointer with len bytes is the caller's writable storage contract. */
    if (!cfg || !password || !owner || *owner || !out || !len ||
        len > NFA_SAE_MAX_PASSWORD || !cfg->ssid_len || cfg->ssid_len > 32 ||
        !cfg->generation || !address(cfg->own) || !address(cfg->peer) ||
        !os_memcmp(cfg->own, cfg->peer, 6) || now > UINT64_MAX - 5000)
        goto done;
    s = os_zalloc(sizeof(*s));
    if (!s) goto done;
    s->generation = cfg->generation;
    s->deadline = now + 5000;
    s->last_clock = now;
    os_memcpy(s->peer, cfg->peer, 6);
    if (sae_set_group(&s->sae, 19) < 0) goto done;
    s->sae.akmp = WPA_KEY_MGMT_SAE;
    pt = sae_derive_pt(groups, cfg->ssid, cfg->ssid_len, password, len, NULL);
    if (!pt || sae_prepare_commit_pt(&s->sae, pt, cfg->own, cfg->peer,
        NULL, NULL) < 0) goto done;
    os_memcpy(s->sae.tmp->bssid, cfg->peer, 6);
    result = commit(s, NULL, now, out);
    if (result == NFA_SAE_SEND) { *owner = s; s = NULL; }
done:
    if (password) wipe(password, len);
    sae_deinit_pt(pt);
    nfa_sae_destroy(s);
    return result;
}

int nfa_sae_receive(struct nfa_sae_session *s, uint64_t generation,
    const uint8_t transmitter[6], const uint8_t *body, size_t len,
    uint64_t now, struct nfa_sae_frame *out)
{
    int groups[] = {19, 0};
    if (out) os_memset(out, 0, sizeof(*out));
    if (!s || !out || !transmitter || !body) return NFA_SAE_ERROR;
    if (generation != s->generation || os_memcmp(transmitter, s->peer, 6))
        return NFA_SAE_IGNORE;
    if (s->phase == FAILED || s->phase == CONSUMED) return NFA_SAE_ERROR;
    if (s->phase == ACCEPTED) return NFA_SAE_IGNORE;
    if (clock_ok(s, now) < 0) return NFA_SAE_ERROR;
    if (len < 6 || len > NFA_SAE_MAX_BODY || WPA_GET_LE16(body) != WLAN_AUTH_SAE)
        return NFA_SAE_IGNORE;
    unsigned seq = WPA_GET_LE16(body + 2), status = WPA_GET_LE16(body + 4);
    if (seq == 1 && s->phase == CONFIRM_SENT) {
        /* A retransmitted exact peer Commit gets our existing Confirm. */
        if (len == s->peer_commit.len && !os_memcmp(body, s->peer_commit.body, len))
            return nfa_sae_retry(s, generation, now, out);
        return NFA_SAE_IGNORE;
    }
    if (seq == 1 && s->phase == COMMIT_SENT) {
        if (status == WLAN_STATUS_ANTI_CLOGGING_TOKEN_REQ) {
            /* H2E token container: group LE16, extension IE, ext-ID, token. */
            if (len < 12 || WPA_GET_LE16(body + 6) != 19 || body[8] != 255 ||
                body[9] < 2 || body[10] != WLAN_EID_EXT_ANTI_CLOGGING_TOKEN ||
                len != 10U + body[9] || ++s->challenges > 3)
                return fail(s);
            struct wpabuf *token = wpabuf_alloc_copy(body + 11, body[9] - 1U);
            if (!token) return fail(s);
            int result = commit(s, token, now, out);
            wpabuf_free(token);
            return result;
        }
        /* H2E status is 126. Status zero is not a downgrade permission. */
        if (status != WLAN_STATUS_SAE_HASH_TO_ELEMENT) return fail(s);
        u16 parsed = sae_parse_commit(&s->sae, body + 6, len - 6,
            NULL, NULL, groups, 1, NULL);
        if (parsed == SAE_SILENTLY_DISCARD) return NFA_SAE_IGNORE;
        if (parsed != WLAN_STATUS_SUCCESS || sae_process_commit(&s->sae) < 0)
            return fail(s);
        s->peer_commit.len = len;
        os_memcpy(s->peer_commit.body, body, len);
        struct wpabuf *buf = wpabuf_alloc(NFA_SAE_MAX_BODY);
        if (!buf) return fail(s);
        header(buf, 2, WLAN_STATUS_SUCCESS);
        if (sae_write_confirm(&s->sae, buf) < 0) {
            wpabuf_free(buf);
            return fail(s);
        }
        s->phase = CONFIRM_SENT;
        s->sae.state = SAE_CONFIRMED;
        return emit(s, buf, out, now);
    }
    if (seq == 2 && s->phase == CONFIRM_SENT) {
        if (status || len != 6 + 2 + SAE_KCK_LEN || !WPA_GET_LE16(body + 6) ||
            sae_check_confirm(&s->sae, body + 6, len - 6, NULL) < 0)
            return fail(s);
        s->sae.state = SAE_ACCEPTED;
        s->phase = ACCEPTED;
        sae_clear_temp_data(&s->sae);
        wipe(&s->last, sizeof(s->last));
        wipe(&s->peer_commit, sizeof(s->peer_commit));
        return NFA_SAE_ACCEPTED;
    }
    return NFA_SAE_IGNORE;
}

int nfa_sae_retry(struct nfa_sae_session *s, uint64_t generation,
    uint64_t now, struct nfa_sae_frame *out)
{
    if (out) os_memset(out, 0, sizeof(*out));
    if (!s || !out) return NFA_SAE_ERROR;
    if (generation != s->generation) return NFA_SAE_IGNORE;
    if (s->phase != COMMIT_SENT && s->phase != CONFIRM_SENT) return NFA_SAE_ERROR;
    if (clock_ok(s, now) < 0) return NFA_SAE_ERROR;
    if (now - s->last_tx < 500) return NFA_SAE_IGNORE;
    if (++s->retries > 3) return fail(s);
    *out = s->last;
    s->last_tx = now;
    return NFA_SAE_SEND;
}

int nfa_sae_take_keys(struct nfa_sae_session *s, uint64_t generation,
    uint64_t now, struct nfa_sae_keys *out)
{
    if (out) os_memset(out, 0, sizeof(*out));
    if (!s || !out || generation != s->generation || s->phase != ACCEPTED)
        return NFA_SAE_ERROR;
    if (clock_ok(s, now) < 0 || s->sae.pmk_len != sizeof(out->pmk)) return fail(s);
    os_memcpy(out->pmk, s->sae.pmk, sizeof(out->pmk));
    os_memcpy(out->pmkid, s->sae.pmkid, sizeof(out->pmkid));
    sae_clear_data(&s->sae);
    s->phase = CONSUMED;
    return NFA_SAE_ACCEPTED;
}

void nfa_sae_destroy(struct nfa_sae_session *s)
{
    if (!s) return;
    sae_clear_data(&s->sae);
    wipe(s, sizeof(*s));
    os_free(s);
}
