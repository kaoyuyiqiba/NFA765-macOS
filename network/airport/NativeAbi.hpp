/* Check loaded metaclass sizes before constructing any native Wi-Fi objects.
 * SPDX-License-Identifier: GPL-2.0-only */
#ifndef NFA_NATIVE_ABI_HPP
#define NFA_NATIVE_ABI_HPP
#include <stddef.h>
namespace NfaNativeAbi {
inline bool matches(const unsigned *actual, const unsigned *expected, size_t count)
{
    if (!actual || !expected || !count) return false;
    for (size_t i = 0; i < count; ++i)
        if (actual[i] != expected[i]) return false;
    return true;
}
}
#endif
