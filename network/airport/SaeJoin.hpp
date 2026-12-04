/* SAE password preflight; radio authentication/association remains unwired.
 * GPL-2.0-only. Does not enable the legacy PMK join path for SAE or 6GHz.
 */
#ifndef QWZ_SAE_JOIN_HPP
#define QWZ_SAE_JOIN_HPP
#include "Join.hpp"
#include "../auth/sae_policy.h"
namespace QwzSaeJoin {
struct Request {
    uint8_t ssid[32], bssid[6], password[128];
    uint16_t channelSpec;
    uint8_t ssidLength;
    uint16_t passwordLength;
};
inline bool translate(const AirportWCL::JoinRequest &in, Request &out)
{
    out = {};
    unsigned channel = in.channelSpec & 255;
    if ((in.channelSpec & 0xff00) != 0x5000 ||
        !channel || channel > 233 || (channel != 2 && (channel - 1) % 4) ||
        in.lowerAuth != 1 || in.upperAuth != (1U << 12) || in.keyCipher != 10 ||
        !in.keyLength || in.keyLength > sizeof(in.key) ||
        !in.ssidLength || in.ssidLength > sizeof(out.ssid) ||
        in.keyIndex || in.rsnLength > sizeof(in.rsn) ||
        nfa_sae_rsn_policy(in.rsn, in.rsnLength) != NFA_SAE_POLICY_OK)
        return false;
    uint8_t any = 0;
    for (auto byte : in.bssid) any |= byte;
    if (!any || (in.bssid[0] & 1)) return false;
    out.ssidLength = uint8_t(in.ssidLength);
    out.passwordLength = uint16_t(in.keyLength);
    out.channelSpec = in.channelSpec;
    memcpy(out.ssid, in.ssid, in.ssidLength);
    memcpy(out.bssid, in.bssid, 6);
    memcpy(out.password, in.key, in.keyLength);
    return true;
}
}
#endif
