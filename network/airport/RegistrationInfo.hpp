/* Driver-owned registration copies for the BSD-only Skywalk bridge.
 * GPL-2.0-only. Do not hand generic IOMalloc buffers to IOFreeType. */
#ifndef QWZ_REGISTRATION_INFO_HPP
#define QWZ_REGISTRATION_INFO_HPP
#include <stddef.h>
#include <string.h>
namespace QwzRegistration {
template<class Network, class Ethernet> struct Owner {
    Network *network;
    Ethernet *ethernet;
    template<class Alloc, class Free>
    bool install(Network *&networkSlot, Ethernet *&ethernetSlot,
                 const Ethernet &source, Alloc alloc, Free release) {
        static_assert(sizeof(Network) <= sizeof(Ethernet), "network registration prefix");
        if (network || ethernet || networkSlot || ethernetSlot) return false;
        Network *n = static_cast<Network *>(alloc(sizeof(Network)));
        if (!n) return false;
        Ethernet *e = static_cast<Ethernet *>(alloc(sizeof(Ethernet)));
        if (!e) { release(n, sizeof(Network)); return false; }
        memcpy(n, &source, sizeof(Network));
        memcpy(e, &source, sizeof(Ethernet));
        networkSlot = network = n;
        ethernetSlot = ethernet = e;
        return true;
    }
    // Called after workers drain, before *either* superclass stop or free.
    // Clear only our borrowed pointers; leave framework-owned slots alone.
    template<class Free>
    void reset(Network **networkSlot, Ethernet **ethernetSlot, Free release) {
        Network *n = network; Ethernet *e = ethernet;
        network = nullptr; ethernet = nullptr;
        if (networkSlot && *networkSlot == n) *networkSlot = nullptr;
        if (ethernetSlot && *ethernetSlot == e) *ethernetSlot = nullptr;
        if (n) release(n, sizeof(Network));
        if (e) release(e, sizeof(Ethernet));
    }
};
}
#endif
