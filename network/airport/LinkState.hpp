/* Sequoia WCLNetManager::updateLinkState / AppleBCMWLANCore wire layout.
 * GPL-2.0-only. A link indication must be acknowledged by the native driver. */
#ifndef QWZ_LINK_STATE_HPP
#define QWZ_LINK_STATE_HPP
#include "WCL.hpp"
namespace QwzLink {
struct Update {
    uint8_t bssid[6];
    bool up, reportState, updateAddress;
    uint32_t debounce;
};
inline bool decode(const void *buffer, size_t length, Update &out) {
    out = {};
    if (!buffer || length < 16) return false;
    const auto bytes = static_cast<const uint8_t *>(buffer);
    memcpy(out.bssid, bytes, sizeof(out.bssid));
    out.up = bytes[6] != 0;
    out.reportState = bytes[7] != 0;
    out.updateAddress = bytes[8] != 0;
    out.debounce = AirportWCL::read32(bytes + 12);
    return true;
}
}
#endif
