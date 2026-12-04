/* SAE authentication transport ABI. BSD-3-Clause (auth/LICENSE).
 * Fixed-width, inline buffers only. No pointers or passwords in status.
 * This protocol does not grant permission to transmit on any channel.
 */
#ifndef NFA_AUTH_WIRE_H
#define NFA_AUTH_WIRE_H
#include <stddef.h>
#include <stdint.h>
#define NFA_AUTH_VERSION 1U
#define NFA_AUTH_CLIENT_TYPE 0x4e534145U
#define NFA_AUTH_MAX_BODY 512U
#define NFA_AUTH_MAX_PASSWORD 128U
#define NFA_AUTH_TIMEOUT_MS 5000U
enum nfa_auth_selector {
    NFA_AUTH_STATUS = 0x4e534100U, NFA_AUTH_CLAIM, NFA_AUTH_NEXT,
    NFA_AUTH_TX, NFA_AUTH_COMPLETE, NFA_AUTH_RELEASE, NFA_AUTH_SELECTOR_END
};
enum nfa_auth_event_kind { NFA_AUTH_START = 1, NFA_AUTH_RX, NFA_AUTH_CANCEL };
enum nfa_auth_reason {
    NFA_AUTH_REASON_NONE, NFA_AUTH_REASON_TIMEOUT, NFA_AUTH_REASON_CLOCK,
    NFA_AUTH_REASON_OVERFLOW, NFA_AUTH_REASON_LEAVE, NFA_AUTH_REASON_RADIO,
    NFA_AUTH_REASON_MAC, NFA_AUTH_REASON_FRONT, NFA_AUTH_REASON_SLEEP,
    NFA_AUTH_REASON_STOP, NFA_AUTH_REASON_OWNER, NFA_AUTH_REASON_FAILED,
    NFA_AUTH_REASON_TX_FAILED, NFA_AUTH_REASON_NEW_JOIN
};
enum nfa_auth_feature {
    NFA_AUTH_FEATURE_ENABLED = 1U,
    /* Never set until radio TX/RX and 6 GHz association are implemented. */
    NFA_AUTH_FEATURE_RADIO = 2U
};
struct nfa_auth_identity {
    uint8_t own[6], peer[6], ssid[32];
    uint16_t frequency_mhz;
    uint8_t ssid_len, reserved;
};
struct nfa_auth_event {
    uint32_t version, size, kind, reason;
    uint64_t generation, event_id, deadline_ms;
    struct nfa_auth_identity identity;
    uint16_t password_len, body_len;
    uint32_t reserved;
    uint8_t password[NFA_AUTH_MAX_PASSWORD], body[NFA_AUTH_MAX_BODY];
};
struct nfa_auth_tx {
    uint32_t version, size;
    uint64_t generation;
    uint16_t frequency_mhz, body_len;
    uint32_t reserved;
    uint8_t body[NFA_AUTH_MAX_BODY];
};
struct nfa_auth_completion {
    uint32_t version, size;
    uint64_t generation;
    uint32_t success, reserved;
    uint8_t pmk[32], pmkid[16];
};
struct nfa_auth_status {
    uint32_t version, size, features, phase;
    uint64_t generation, started, cancelled, completed, stale, overflow;
    uint32_t owner_present, reason;
};
#if defined(__cplusplus)
#define NFA_AUTH_ASSERT static_assert
#else
#define NFA_AUTH_ASSERT _Static_assert
#endif
NFA_AUTH_ASSERT(sizeof(struct nfa_auth_identity) == 48, "auth identity ABI");
NFA_AUTH_ASSERT(sizeof(struct nfa_auth_event) == 736, "auth event ABI");
NFA_AUTH_ASSERT(offsetof(struct nfa_auth_event, password) == 96, "auth password ABI");
NFA_AUTH_ASSERT(sizeof(struct nfa_auth_tx) == 536, "auth tx ABI");
NFA_AUTH_ASSERT(sizeof(struct nfa_auth_completion) == 72, "auth completion ABI");
NFA_AUTH_ASSERT(sizeof(struct nfa_auth_status) == 72, "auth status ABI");
#undef NFA_AUTH_ASSERT
static inline void nfa_auth_wipe(void *ptr, size_t size)
{
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (size--) *p++ = 0;
}
#endif
