/* Host-side native message bounds/security regression tests. GPL-2.0-only. */
#include "../airport/Scan.hpp"
#include "../airport/RadioLifecycle.hpp"
#include "../airport/NativeAbi.hpp"
#include "../compat/include/qwzmac/scan_observation.h"
#include <assert.h>
#include <stdio.h>
int main()
{
    const unsigned expected[] = {0x128,0x50,0xb0,0xd0,0x110,0x118,0x120,0x120};
    unsigned actual[8]; memcpy(actual,expected,sizeof(actual));
    assert(NfaNativeAbi::matches(actual,expected,8));
    actual[2]=0xb8; // Actual injected DW1560 IOSkywalk UUID 035A9AD9...
    assert(!NfaNativeAbi::matches(actual,expected,8));
    assert(!NfaNativeAbi::matches(nullptr,expected,8));
    // AP A remains in the net80211 cache after it disappears. Scan 11
    // must publish B alone, not relabel A's observation from scan 10.
    qwzmac_scan_observation apA = {}, apB = {};
    assert(qwzmac_scan_observe(&apA, 10));
    assert(qwzmac_scan_observed(&apA, 10));
    assert(!qwzmac_scan_observe(&apA, 10)); // RSSI is not reset per frame
    assert(qwzmac_scan_observe(&apB, 11));
    assert(!qwzmac_scan_observed(&apA, 11));
    assert(qwzmac_scan_observed(&apB, 11));
    // Cache reads and ordinary RX cannot renew native-scan freshness.
    assert(!qwzmac_scan_observe(&apA, 0));
    assert(!qwzmac_scan_observed(&apA, 11));
    assert(!qwzmac_scan_observed(&apA, 0));
    // Partial scan of another channel doesn't delete A. Actual reception
    // in a later scan republishes it and restarts its RSSI baseline.
    assert(apA.ticket == 10);
    assert(qwzmac_scan_observe(&apA, 12));
    assert(qwzmac_scan_observed(&apA, 12));
    assert(!qwzmac_scan_observed(&apB, 12));
    // Publication rights are distinct from being queued for the next cycle.
    assert(!qwzmac_scan_publishable(0,0,0,0,1));
    assert(!qwzmac_scan_publishable(12,11,10,0,1)); // pending 12 is not active
    assert(qwzmac_scan_publishable(12,12,11,0,1)); // genuine running observations
    assert(!qwzmac_scan_publishable(12,12,11,0,0)); // final requires completion
    assert(qwzmac_scan_publishable(12,0,12,0,1)); // completed between poll and copy
    assert(qwzmac_scan_publishable(12,0,12,0,0));
    assert(!qwzmac_scan_publishable(12,0,12,5,1)); // failed scans cannot renew results
    assert(!qwzmac_scan_publishable(12,12,12,5,1)); // failure wins over inconsistent active ID
    assert(!qwzmac_scan_publishable(12,13,13,0,1)); // no old ticket reuse

    QwzScan::ProgressResults progress = {};
    qwzmac_scan_bss seen = {}; seen.bssid[0]=2; seen.channel=100;
    assert(progress.publish(seen,false));
    assert(!progress.publish(seen,false)); // polling a cache is not another RX event
    memcpy(seen.ssid,"test",4); seen.ssid_len=4;
    assert(progress.publish(seen,false)); // hidden beacon -> named probe response
    assert(!progress.publish(seen,false));
    seen.channel=36; assert(progress.publish(seen,false));
    seen.rssi_dbm=-40;
    assert(!progress.publish(seen,false)); // interim RSSI refresh is batched at completion
    assert(progress.publish(seen,true)); // final always supplies latest RSSI/security
    for (unsigned i=1;i<128;++i) { seen.bssid[5]=uint8_t(i); assert(progress.publish(seen,false)); }
    seen.bssid[5]=128;
    assert(!progress.publish(seen,false)); // bounded progress state
    assert(progress.publish(seen,true)); // capacity cannot suppress final snapshot
    progress.reset(); assert(progress.publish(seen,false)); // new request can rediscover it
    QwzRadio::State radio = {};
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_UP) ==
        (QwzRadio::EndReset | QwzRadio::Available));
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_UP) == 0);
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_GOING_DOWN) == QwzRadio::BeginReset);
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_GOING_DOWN) == 0);
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_DOWN) == QwzRadio::Unavailable);
    assert(radio.resetPending && !radio.available);
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_UP) ==
        (QwzRadio::EndReset | QwzRadio::Available));
    assert(!radio.resetPending && radio.available);
    // Coalesced DOWN still begins one reset; repeated DOWN cannot begin another.
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_DOWN) ==
        (QwzRadio::BeginReset | QwzRadio::Unavailable));
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_DOWN) == QwzRadio::Unavailable);
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_UP) ==
        (QwzRadio::EndReset | QwzRadio::Available));
    // DOWN may be coalesced away between GOING_DOWN and UP.
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_GOING_DOWN) == QwzRadio::BeginReset);
    assert(QwzRadio::transition(radio, QWZMAC_RADIO_UP) ==
        (QwzRadio::EndReset | QwzRadio::Available));
    assert(!radio.resetPending);
    uint8_t wire[0x1550] = {};
    wire[0x40] = 1;
    AirportWCL::ScanRequest request;
    assert(!AirportWCL::decodeScan(wire, 0x57, request));
    assert(AirportWCL::decodeScan(wire, 0x58, request));
    assert(QwzScan::supported(request));
    wire[0x54] = 1;
    assert(!AirportWCL::decodeScan(wire, 0x58, request));
    wire[0x54] = 0x91; wire[0x55] = 1; // 401 channels: reject even in full buffer
    assert(!AirportWCL::decodeScan(wire, sizeof(wire), request));
    wire[0x54] = wire[0x55] = 0;
    wire[0x1c] = 33;
    assert(!AirportWCL::decodeScan(wire, sizeof(wire), request));
    wire[0x1c] = 0;
    wire[0x40] = 2;
    assert(AirportWCL::decodeScan(wire, sizeof(wire), request));
    assert(QwzScan::supported(request));
    auto passive = QwzScan::driverRequest(request);
    assert(!passive.active && !passive.restricted);
    request.channelCount = 1; request.channels[100 / 8] |= 1U << (100 % 8);
    auto restricted = QwzScan::driverRequest(request);
    assert(restricted.restricted && !restricted.active);
    assert(restricted.channels[100 / 8] == (1U << (100 % 8)));
    request.type = 1; request.ssidLength = 4;
    memcpy(request.ssid, "test", 4);
    auto directed = QwzScan::driverRequest(request);
    assert(directed.active && directed.ssid_len == 4);
    assert(!memcmp(directed.ssid, "test", 4));
    request.type = 2;
    assert(QwzScan::supported(request));
    directed = QwzScan::driverRequest(request);
    assert(!directed.active && directed.ssid_len == 4);
    assert(!memcmp(directed.ssid, "test", 4));
    request.ssidLength = 33; assert(!QwzScan::supported(request));
    request = {}; request.type = 1;
    request.bssid[2] = 0xff;
    assert(!QwzScan::supported(request)); // mixed zero/broadcast isn't wildcard
    memset(request.bssid, 0xff, 6);
    assert(QwzScan::supported(request));

    qwzmac_scan_bss b = {};
    b.channel = 100; b.rssi_dbm = -63; b.interval = 100;
    b.capability = 0x11;
    memcpy(b.ssid, "test", 4); b.ssid_len = 4;
    // Realistic RSN IE: WPA2/CCMP PSK, PMF capable. Never rewrite these bytes.
    const uint8_t security[] = {48,20,1,0,0,15,172,4,1,0,0,15,172,4,
                               1,0,0,15,172,2,128,0};
    memcpy(b.ies, security, sizeof(security)); b.ie_len = sizeof(security);
    QwzScan::Message message;
    size_t size = QwzScan::encode(b, message);
#if defined(__IO80211_TARGET) && __IO80211_TARGET == __MAC_15_2
    constexpr size_t metadataSize = 0x40;
    constexpr size_t flagsOffset = 0x3c;
#else
    constexpr size_t metadataSize = 0x44;
    constexpr size_t flagsOffset = 0x40;
#endif
    assert(size == metadataSize + sizeof(security));
    auto bytes = reinterpret_cast<const uint8_t *>(&message);
    assert(bytes[4] == 100 && bytes[5] == 0xd0); // exact Tahoe channel spec
    assert(bytes[0x26] == 4 && bytes[0x27] == 100);
    assert(AirportWCL::read32(bytes + 0x30) == uint32_t(-63));
    assert(AirportWCL::read32(bytes + flagsOffset) ==
        (AirportWCL::SSIDPresent | AirportWCL::RSSIValid));
    assert(!memcmp(bytes + metadataSize, security, sizeof(security)));
    // TestNet5 advertises PSK + PSK-SHA256 + SAE, optional PMF.
    // Preserve capabilities, PMKIDs, BIP suite and the following vendor IE.
    const uint8_t transition[] = {
        48,50,1,0,0,15,172,4,1,0,0,15,172,4,
        3,0,0,15,172,2,0,15,172,6,0,15,172,8,0x8c,0,
        1,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,
        0,15,172,6,221,3,1,2,3
    };
    // RSN is 52 bytes total; remaining bytes are a separate IE.
    static_assert(sizeof(transition) == 57, "transition fixture size");
    memcpy(b.ies, transition, sizeof(transition)); b.ie_len = sizeof(transition);
    size = QwzScan::encode(b, message);
    assert(size == metadataSize + sizeof(transition) - 8);
    assert(message.metadata.ieLength == sizeof(transition) - 8);
    assert(message.ies[1] == 42);
    assert(AirportWCL::read16(message.ies + 14) == 1);
    assert(!memcmp(message.ies + 16, security + 16, 4));
    assert(!memcmp(message.ies + 20, transition + 28, sizeof(transition) - 28));
    assert(!memcmp(b.ies, transition, sizeof(transition))); // original handshake IE intact
    assert(AirportWCL::validIEs(message.ies, message.metadata.ieLength));
    assert(AirportWCL::selectWPA2TransitionMode(message.ies, message.metadata.ieLength)
           == message.metadata.ieLength); // idempotent
    // Plain PSK+SAE transition networks are also supported.
    uint8_t two[sizeof(transition)]; memcpy(two, transition, sizeof(two));
    memmove(two + 20, two + 24, sizeof(two) - 24);
    two[1] -= 4; two[14] = 2;
    assert(AirportWCL::selectWPA2TransitionMode(two, sizeof(two) - 4) == sizeof(two) - 8);
    // SAE-only and SHA256+SAE without plain PSK must remain untouched.
    for (unsigned mode = 0; mode < 8; ++mode) {
        uint8_t rejected[sizeof(transition)]; memcpy(rejected, transition, sizeof(rejected));
        if (mode == 0) rejected[28] |= 0x40; // PMF required
        if (mode == 1) rejected[28] &= ~0x80; // not PMF capable
        if (mode == 2) rejected[19] = 1; // enterprise AKM
        if (mode == 3) rejected[16] = 1; // unknown OUI
        if (mode == 4) rejected[19] = 8; // SAE only (plus SHA256)
        if (mode == 5) rejected[19] = 6; // no plain PSK
        if (mode == 6) rejected[14] = 255; // invalid AKM count
        if (mode == 7) rejected[8] = 255; // invalid pairwise count
        uint8_t original[sizeof(rejected)]; memcpy(original, rejected, sizeof(original));
        assert(AirportWCL::selectWPA2TransitionMode(rejected, sizeof(rejected)) == sizeof(rejected));
        assert(!memcmp(original, rejected, sizeof(original)));
    }
    // Every truncated prefix is bounded; a malformed IE must remain unchanged.
    for (size_t n = 0; n < sizeof(transition); ++n) {
        uint8_t prefix[sizeof(transition)]; memcpy(prefix, transition, sizeof(prefix));
        size_t result = AirportWCL::selectWPA2TransitionMode(prefix, n);
        assert(result <= n);
        if (!AirportWCL::validIEs(transition, n))
            assert(result == n && !memcmp(prefix, transition, sizeof(prefix)));
    }
    b.ie_len = sizeof(b.ies) + 1;
    assert(!QwzScan::encode(b, message));
    b.ie_len = 1; // truncated IE header
    assert(!QwzScan::encode(b, message));
    b.ie_len = sizeof(security) - 1; // truncated security IE body
    assert(!QwzScan::encode(b, message));
    b.ie_len = sizeof(security); b.ssid_len = 33;
    assert(!QwzScan::encode(b, message));
    b.ssid_len = 4; b.channel = 0;
    assert(!QwzScan::encode(b, message));
    puts("airport scan wire/bounds/security tests: OK");
}
