/* Verified against AppleBCMWLANCore on 24H32: feature 0x26 (PMF),
 * 0x41 (WPA3 SAE), 0x64 (SAE H2E). Struct has a 4-byte version prefix;
 * getCARD_CAPABILITIES writes offsets 0x0a/0x0d/0x10 respectively.
 * Advertise only our implemented personal SAE path, never FT or enterprise.
 * SPDX-License-Identifier: GPL-2.0-only */
#ifndef NFA_CARD_SECURITY_CAPABILITIES_HPP
#define NFA_CARD_SECURITY_CAPABILITIES_HPP
#include <stdint.h>
#include <stddef.h>
namespace NfaCardSecurity {
template <size_t N> inline void apply(uint8_t (&caps)[N], bool saeBackend)
{
    static_assert(N > 12, "SAE H2E requires the current capability ABI");
    if (!saeBackend) return;
    caps[6] |= 0x10;  // PMF, bit 52
    caps[9] |= 0x08;  // WPA3 SAE, bit 75
    caps[12] |= 0x08; // SAE H2E, bit 99
}
}
#endif
