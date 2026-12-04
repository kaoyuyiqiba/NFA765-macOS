#include "Lhdc.h"
#include <algorithm>
namespace nfa {
bool parseLhdcCaps(const Bytes &payload,LhdcCaps &caps) {
    bool found=false,transport=false;LhdcCaps result{};
    for(size_t i=0;i<payload.size();) {
        if(payload.size()-i<2)throw std::runtime_error("truncated LHDC service header");
        uint8_t category=payload[i++],length=payload[i++];
        if(length>payload.size()-i)throw std::runtime_error("truncated LHDC service payload");
        const uint8_t *p=payload.data()+i;
        if(category==1){if(length)throw std::runtime_error("invalid media transport");transport=true;}
        if(category==8){if(length)throw std::runtime_error("invalid delay reporting");result.delayReporting=true;}
        if(category==7 && length>=8 && p[0]==0 && p[1]==0xff && p[2]==0x3a && p[3]==5 &&
           p[4]==0 && p[5]==0 && p[6]==0x32 && p[7]==0x4c) {
            if(found || length!=11)throw std::runtime_error("invalid legacy LHDC capability");
            result.format=p[8];result.features=p[9];result.split=p[10];found=true;
        }
        i+=length;
    }
    if(found && !transport)throw std::runtime_error("LHDC sink has no media transport");
    if(found)caps=result;
    return found;
}
LhdcCaps chooseLhdc(const LhdcCaps &caps) {
    if(!(caps.format&8) || !(caps.format&0x10) || !(caps.split&1) || (caps.features&15)!=1)
        throw std::runtime_error("LHDC V2 44.1 kHz / 24-bit stereo is unavailable");
    uint8_t maxBitrate=caps.features&0x30;
    if(maxBitrate==0x30)throw std::runtime_error("reserved LHDC maximum bitrate");
    // Keep the sink's version and maximum bitrate fields. Disable low latency,
    // channel splitting and optional enhancements absent from the encoder.
    return {0x18,uint8_t(1|maxBitrate),1,caps.delayReporting};
}
Bytes lhdcServices(const LhdcCaps &caps) {
    Bytes bytes={1,0,7,11,0,0xff,0x3a,5,0,0,0x32,0x4c,caps.format,caps.features,caps.split};
    if(caps.delayReporting)bytes.insert(bytes.end(),{8,0});
    return bytes;
}
Bytes lhdcConfigurationPayload(uint8_t remote,uint8_t local,const LhdcCaps &caps) {
    if(!remote || remote>62 || !local || local>62 || caps.format!=0x18 || caps.split!=1 ||
       (caps.features&0xcf)!=1 || (caps.features&0x30)==0x30)
        throw std::runtime_error("invalid LHDC configuration");
    Bytes bytes={uint8_t(remote<<2),uint8_t(local<<2)};
    auto services=lhdcServices(caps);bytes.insert(bytes.end(),services.begin(),services.end());return bytes;
}
std::vector<Bytes> LhdcPacketizer::packetize(const Bytes &frame,size_t samples,size_t mtu) {
    if(frame.size()<4 || (samples!=512 && samples!=256) || mtu<=14 || mtu>65535)
        throw std::runtime_error("invalid LHDC media frame or MTU");
    uint32_t header=uint32_t(frame[0])|uint32_t(frame[1])<<8|uint32_t(frame[2])<<16|uint32_t(frame[3])<<24;
    if(header>>24!=0x4c || ((header&0xfffff)>>8)!=frame.size())
        throw std::runtime_error("LHDC encoded frame header length mismatch");
    size_t capacity=mtu-14;
    std::vector<Bytes> packets;
    for(size_t offset=0;offset<frame.size();) {
        size_t count=std::min(capacity,frame.size()-offset);
        bool fragmented=frame.size()>capacity;
        uint8_t flags=1; // ordinary latency, no low-latency extension
        if(!fragmented)flags|=4; // one complete codec frame
        else {
            flags|=0x80;
            if(!offset)flags|=0x40|4;
            if(offset+count==frame.size())flags|=0x20;
        }
        Bytes p={0x80,96,uint8_t(sequence>>8),uint8_t(sequence),
                 uint8_t(timestamp>>24),uint8_t(timestamp>>16),uint8_t(timestamp>>8),uint8_t(timestamp),
                 uint8_t(ssrc>>24),uint8_t(ssrc>>16),uint8_t(ssrc>>8),uint8_t(ssrc),flags,mediaSequence};
        p.insert(p.end(),frame.begin()+offset,frame.begin()+offset+count);
        packets.push_back(std::move(p));sequence++;mediaSequence++;offset+=count;
    }
    timestamp+=uint32_t(samples);return packets;
}
}
