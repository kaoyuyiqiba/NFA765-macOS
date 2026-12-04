/* Regression: the real mountroot hook must finish radio startup before the
 * ready callback exposes getPOWER. Association loss must not imply OFF. */
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <vector>
static std::vector<int> events;
static bool backendOn, initFails;
struct device { bool attached; struct { uint8_t ic_myaddr[6]; } sc_ic; };
struct qwx_softc : device {};
struct qwzmac_dev { struct { void (*ready)(void *, const uint8_t *); void *cookie; } ops; };
static qwzmac_dev backend;
static qwzmac_dev *qwzmac_the_dev = &backend;
struct mountroot_hook { device *dev; void (*fn)(device *); };
static int mountroot_pending = 1;
static uint64_t getnsecuptime() { return 1; }
static void mountroot_report(device *) {}
static void qwzmac_up(qwzmac_dev *) { events.push_back(2); backendOn = !initFails; }
static void qwzmac_radio_now(qwzmac_dev *) { events.push_back(4); }
static void qwzmac_spl_lock() {}
static void qwzmac_spl_unlock() {}
static void qwzmac_wakeup(void *, int) {}
static void free(void *p, int, size_t) { std::free(p); }
enum { M_DEVBUF = 1, IFF_UP = 1, IFF_RUNNING = 0x40 };
enum IO80211LinkState { kIO80211NetworkLinkDown, kIO80211NetworkLinkUp };
struct QwzAirport { bool on; bool radioOn() const { return on; } };
#define OSDynamicCast(type, value) (value)
static unsigned bsdFlags;
static void ifnet_set_flags(void *, unsigned flags, unsigned mask) { bsdFlags = (bsdFlags & ~mask) | flags; }
struct QwzAirportEthernet {
    QwzAirport *controller;
    QwzAirport *getController() { return controller; }
    void *getIfnet() { return this; }
    bool setLinkState(IO80211LinkState);
};
#include "../build/test/boot_power_impl.cpp"
int main()
{
    qwx_softc dev; dev.attached = true;
    backend.ops.ready = [](void *, const uint8_t *) {
        events.push_back(3);
        assert(backendOn == !initFails);
    };
    for (bool fail : {false, true}) {
        events.clear(); backendOn = false; initFails = fail; mountroot_pending = 1;
        auto hook = static_cast<mountroot_hook *>(std::malloc(sizeof(mountroot_hook)));
        *hook = {&dev, [](device *) { events.push_back(1); }};
        mountroot_thread(hook);
        assert((events == std::vector<int>{1, 2, 3, 4}) && mountroot_pending == 0);
    }
    QwzAirport controller = {true};
    QwzAirportEthernet interface = {&controller};
    bsdFlags = 0x8000;
    interface.setLinkState(kIO80211NetworkLinkDown);
    assert(bsdFlags == (0x8000 | IFF_UP)); // powered, not associated
    interface.setLinkState(kIO80211NetworkLinkUp);
    assert(bsdFlags == (0x8000 | IFF_UP | IFF_RUNNING));
    interface.setLinkState(kIO80211NetworkLinkDown);
    assert(bsdFlags == (0x8000 | IFF_UP)); // lose association, keep radio ON
    controller.on = false;
    interface.setLinkState(kIO80211NetworkLinkDown);
    assert(bsdFlags == 0x8000); // actual OFF must still work
    interface.setLinkState(kIO80211NetworkLinkUp);
    assert(bsdFlags == 0x8000); // stale link event cannot override user OFF
    controller.on = true;
    interface.setLinkState(kIO80211NetworkLinkDown);
    assert(bsdFlags == (0x8000 | IFF_UP)); // next ON can auto-join
    std::puts("boot readiness and independent radio/link flags tests: OK");
}
