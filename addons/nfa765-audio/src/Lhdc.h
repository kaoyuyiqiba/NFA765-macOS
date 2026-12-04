#pragma once
#include "Avdtp.h"
namespace nfa {
struct LhdcCaps {
    uint8_t format=0,features=0,split=0;
    bool delayReporting=false;
};
// Legacy LHDC V2, vendor 0x053a / codec 0x4c32. V3/V5 require different IDs.
bool parseLhdcCaps(const Bytes &,LhdcCaps &);
Bytes lhdcServices(const LhdcCaps &);
LhdcCaps chooseLhdc(const LhdcCaps &);
Bytes lhdcConfigurationPayload(uint8_t remoteSeid,uint8_t localSeid,const LhdcCaps &);
class LhdcPacketizer {
    uint16_t sequence;
    uint8_t mediaSequence;
    uint32_t timestamp,ssrc;
public:
    explicit LhdcPacketizer(uint32_t ssrc,uint16_t sequence=0,uint32_t timestamp=0,uint8_t mediaSequence=0)
        :sequence(sequence),mediaSequence(mediaSequence),timestamp(timestamp),ssrc(ssrc){}
    std::vector<Bytes> packetize(const Bytes &frame,size_t samples,size_t mtu);
};
}
