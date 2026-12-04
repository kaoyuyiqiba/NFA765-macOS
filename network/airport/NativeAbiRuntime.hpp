/* OSMetaClass is a public, stable interface; no Skywalk objects are accessed. */
#ifndef NFA_NATIVE_ABI_RUNTIME_HPP
#define NFA_NATIVE_ABI_RUNTIME_HPP
#include "NativeAbi.hpp"
#include <Airport/Apple80211.h>
inline bool nfaNativeRuntimeAbiMatches()
{
    const unsigned actual[] = {
        IO80211Controller::metaClass->getClassSize(),
        IO80211WorkQueue::metaClass->getClassSize(),
        IOSkywalkInterface::metaClass->getClassSize(),
        IOSkywalkNetworkInterface::metaClass->getClassSize(),
        IOSkywalkEthernetInterface::metaClass->getClassSize(),
        IO80211SkywalkInterface::metaClass->getClassSize(),
        IO80211InfraInterface::metaClass->getClassSize(),
        IO80211InfraProtocol::metaClass->getClassSize()
    };
    const unsigned expected[] = {0x128, 0x50, 0xb0, 0xd0, 0x110, 0x118, 0x120, 0x120};
    return NfaNativeAbi::matches(actual, expected, sizeof(actual) / sizeof(actual[0]));
}
#endif
