/* Bounded 6 GHz SAE preflight; no passwords or radio operations. GPL-2.0-only.
 * Minimal supported profile: SAE/group19/H2E, CCMP-128, BIP-CMAC-128 and PMF.
 * A successful preflight is not permission to associate or transmit.
 */
#ifndef NFA_SAE_POLICY_H
#define NFA_SAE_POLICY_H
#include <stddef.h>
#include <stdint.h>
#ifdef _KERNEL
#include <sys/systm.h>
#else
#include <string.h>
#endif
enum nfa_sae_policy_result {
    NFA_SAE_POLICY_OK, NFA_SAE_POLICY_MALFORMED, NFA_SAE_POLICY_MISSING_RSN,
    NFA_SAE_POLICY_UNSUPPORTED_CIPHER, NFA_SAE_POLICY_UNSUPPORTED_AKM,
    NFA_SAE_POLICY_PMF_REQUIRED, NFA_SAE_POLICY_H2E_REQUIRED
};
static inline unsigned nfa_sae_le16(const uint8_t *p)
{ return p[0] | (unsigned)p[1] << 8; }
static inline int nfa_sae_selector(const uint8_t *p, unsigned type)
{ return p[0] == 0 && p[1] == 15 && p[2] == 172 && p[3] == type; }
/* Whole RSN IE, not just its payload. Reject duplicate/ambiguous profiles. */
static inline enum nfa_sae_policy_result
nfa_sae_rsn_policy(const uint8_t *rsn, size_t len)
{
    if (!rsn || len < 2 || len > 257 || rsn[0] != 48 || len != (size_t)rsn[1] + 2)
        return NFA_SAE_POLICY_MALFORMED;
    const uint8_t *p = rsn + 2, *end = rsn + len;
    if (end - p < 8 || nfa_sae_le16(p) != 1) return NFA_SAE_POLICY_MALFORMED;
    p += 2;
    if (!nfa_sae_selector(p, 4)) return NFA_SAE_POLICY_UNSUPPORTED_CIPHER;
    p += 4;
    unsigned count = nfa_sae_le16(p); p += 2;
    if (!count || count > (size_t)(end - p) / 4) return NFA_SAE_POLICY_MALFORMED;
    /* This initial implementation supports exactly CCMP-128. */
    for (unsigned i = 0; i < count; ++i, p += 4)
        if (!nfa_sae_selector(p, 4)) return NFA_SAE_POLICY_UNSUPPORTED_CIPHER;
    if (end - p < 2) return NFA_SAE_POLICY_MALFORMED;
    count = nfa_sae_le16(p); p += 2;
    if (!count || count > (size_t)(end - p) / 4) return NFA_SAE_POLICY_MALFORMED;
    for (unsigned i = 0; i < count; ++i, p += 4)
        if (!nfa_sae_selector(p, 8)) return NFA_SAE_POLICY_UNSUPPORTED_AKM;
    if (end - p < 2) return NFA_SAE_POLICY_MALFORMED;
    unsigned caps = nfa_sae_le16(p); p += 2;
    if ((caps & 0xc0) != 0xc0) return NFA_SAE_POLICY_PMF_REQUIRED;
    if (p == end) return NFA_SAE_POLICY_OK; /* default group management cipher */
    if (end - p < 2) return NFA_SAE_POLICY_MALFORMED;
    count = nfa_sae_le16(p); p += 2;
    if (count > (size_t)(end - p) / 16) return NFA_SAE_POLICY_MALFORMED;
    p += count * 16U;
    if (p == end) return NFA_SAE_POLICY_OK;
    if (end - p != 4) return NFA_SAE_POLICY_MALFORMED;
    return nfa_sae_selector(p, 6) ? NFA_SAE_POLICY_OK : NFA_SAE_POLICY_UNSUPPORTED_CIPHER;
}
static inline enum nfa_sae_policy_result
nfa_sae_6ghz_policy(const uint8_t *ies, size_t len)
{
    const uint8_t *rsn = NULL, *rsnxe = NULL;
    size_t rsn_len = 0;
    if (!ies || !len || len > 1536) return NFA_SAE_POLICY_MALFORMED;
    while (len) {
        if (len < 2 || (size_t)ies[1] + 2 > len) return NFA_SAE_POLICY_MALFORMED;
        size_t next = (size_t)ies[1] + 2;
        if (ies[0] == 48) {
            if (rsn) return NFA_SAE_POLICY_MALFORMED;
            rsn = ies; rsn_len = next;
        } else if (ies[0] == 244) {
            if (rsnxe || !ies[1] || (unsigned)(ies[2] & 15) + 1 != ies[1])
                return NFA_SAE_POLICY_MALFORMED;
            rsnxe = ies;
        }
        ies += next; len -= next;
    }
    if (!rsn) return NFA_SAE_POLICY_MISSING_RSN;
    enum nfa_sae_policy_result result = nfa_sae_rsn_policy(rsn, rsn_len);
    if (result != NFA_SAE_POLICY_OK) return result;
    if (!rsnxe || !(rsnxe[2] & 0x20)) return NFA_SAE_POLICY_H2E_REQUIRED;
    return NFA_SAE_POLICY_OK;
}
#endif
