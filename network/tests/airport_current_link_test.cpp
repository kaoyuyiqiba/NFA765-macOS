#include "../airport/CurrentLink.hpp"
#include "../airport/LinkState.hpp"
#include <assert.h>
#include <stdio.h>
int main() {
    assert(QwzCurrentLink::rateMbps(2401960784ULL)==2402);
    assert(QwzCurrentLink::rateMbps(866666666ULL)==867);
    assert(QwzCurrentLink::rateMbps(300000000ULL)==300);
    assert(QwzCurrentLink::rateMbps(0)==0);
    // Exact 24H32 WCLNetManager::updateLinkState stack payload: BSSID,
    // up, reportState, updateAddress, three unspecified bytes, debounce.
    uint8_t wire[16] = {2,3,4,5,6,7,1,1,1,0xaa,0xaa,0xaa,0x78,0x56,0x34,0x12};
    QwzLink::Update link;
    assert(!QwzLink::decode(nullptr,16,link));
    for (size_t n=0; n<16; ++n) assert(!QwzLink::decode(wire,n,link));
    assert(QwzLink::decode(wire,sizeof(wire),link));
    assert(!memcmp(link.bssid,wire,6) && link.up && link.reportState && link.updateAddress);
    assert(link.debounce==0x12345678);
    wire[7]=0; wire[8]=0;
    assert(QwzLink::decode(wire,16,link) && link.up && !link.reportState && !link.updateAddress);
    wire[6]=0;
    assert(QwzLink::decode(wire,16,link) && !link.up && link.debounce==0x12345678);

    qwzmac_native_status s = {};
    QwzCurrentLink::Channel out;
    assert(!QwzCurrentLink::channel(s,out));
    s.station.state=4; s.station.channel=100; s.station.width_mhz=20;
    s.channel_flags=QWZMAC_CHAN_5GHZ | QWZMAC_CHAN_PASSIVE | QWZMAC_CHAN_DFS;
    assert(QwzCurrentLink::channel(s,out));
    assert(out.version==1 && out.channelVersion==1 && out.number==100);
    assert(out.flags==(QwzCurrentLink::Band5 | QwzCurrentLink::Width20 | QwzCurrentLink::DFS));
    assert(!(out.flags & QwzCurrentLink::Active)); // DFS/passive is not an active channel
    s.station.channel=13; s.channel_flags=QWZMAC_CHAN_2GHZ;
    assert(QwzCurrentLink::channel(s,out));
    assert(out.flags==(QwzCurrentLink::Band2 | QwzCurrentLink::Width20 | QwzCurrentLink::Active));
    s.station.width_mhz=40; s.channel_flags|=QWZMAC_CHAN_EXT_ABOVE;
    assert(QwzCurrentLink::channel(s,out) && (out.flags & QwzCurrentLink::Above));
    assert((out.flags & QwzCurrentLink::Width40) && !(out.flags & QwzCurrentLink::Width20));
    s.station.width_mhz=20;
    assert(QwzCurrentLink::channel(s,out) && !(out.flags & QwzCurrentLink::Above));
    s.station.width_mhz=80; s.station.channel=36; s.channel_flags=QWZMAC_CHAN_5GHZ;
    assert(QwzCurrentLink::channel(s,out) && (out.flags & QwzCurrentLink::Width80));
    s.station.width_mhz=160;
    assert(QwzCurrentLink::channel(s,out) && (out.flags & QwzCurrentLink::Width160));
    s.station.width_mhz=0;
    assert(!QwzCurrentLink::channel(s,out) && !out.number && !out.flags);
    s.station.width_mhz=20; s.station.channel=0;
    assert(!QwzCurrentLink::channel(s,out));
    s.station.channel=197;
    assert(!QwzCurrentLink::channel(s,out));
    s.station.channel=100; s.channel_flags=0;
    assert(!QwzCurrentLink::channel(s,out));
    s.channel_flags=QWZMAC_CHAN_2GHZ | QWZMAC_CHAN_5GHZ;
    assert(!QwzCurrentLink::channel(s,out));
    s.channel_flags=QWZMAC_CHAN_5GHZ;
    assert(QwzCurrentLink::channel(s,out));
    s.channel_flags=QWZMAC_CHAN_6GHZ; s.station.channel=37;
    assert(QwzCurrentLink::channel(s,out) && out.number==37);
    assert(out.flags==(QwzCurrentLink::Band6|QwzCurrentLink::Width20|QwzCurrentLink::Active));
    s.station.channel=233; assert(QwzCurrentLink::channel(s,out));
    s.station.channel=2; assert(QwzCurrentLink::channel(s,out));
    s.station.channel=38; assert(!QwzCurrentLink::channel(s,out));
    s.station.channel=37; s.channel_flags|=QWZMAC_CHAN_5GHZ;
    assert(!QwzCurrentLink::channel(s,out));
    s.channel_flags=QWZMAC_CHAN_6GHZ;
    s.station.state=1;
    assert(!QwzCurrentLink::channel(s,out) && !out.number); // no stale channel after leave
    puts("airport current link channel/width/band/passive/DFS/stale-state tests: OK");
}
