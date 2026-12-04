#include "Avdtp.h"
#include <algorithm>

namespace nfa {
static uint32_t le32(const uint8_t *p) {
    return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
}
std::vector<Endpoint> parseEndpoints(const Bytes &payload) {
    if (payload.size()%2) throw std::runtime_error("truncated AVDTP endpoint list");
    std::vector<Endpoint> endpoints;
    for(size_t i=0;i<payload.size();i+=2) {
        uint8_t seid=payload[i]>>2;
        if (!seid || seid>62 || (payload[i]&1) || (payload[i+1]&7)) throw std::runtime_error("invalid AVDTP endpoint");
        if (std::any_of(endpoints.begin(),endpoints.end(),[&](const Endpoint &e){return e.seid==seid;}))
            throw std::runtime_error("duplicate AVDTP SEID");
        endpoints.push_back({seid,bool(payload[i]&2),bool(payload[i+1]&8),uint8_t(payload[i+1]>>4)});
    }
    return endpoints;
}
bool parseAptxCaps(const Bytes &payload,AptxCaps &caps) {
    AptxCaps result{}; bool found=false,transport=false;
    for(size_t i=0;i<payload.size();) {
        if (payload.size()-i<2) throw std::runtime_error("truncated AVDTP capability header");
        uint8_t category=payload[i],length=payload[i+1];i+=2;
        if (length>payload.size()-i) throw std::runtime_error("truncated AVDTP capability payload");
        const auto *p=payload.data()+i;
        if (category==1) { if(length) throw std::runtime_error("invalid media transport capability");transport=true; }
        if (category==8) { if(length) throw std::runtime_error("invalid delay reporting capability");result.delayReporting=true; }
        if (category==7 && length>=8 && p[0]==0 && p[1]==0xff && le32(p+2)==0x4f && p[6]==1 && p[7]==0) {
            if(length!=9 || found) throw std::runtime_error("invalid classic aptX capability");
            result.rates=p[8]>>4;result.modes=p[8]&15;found=true;
        }
        i+=length;
    }
    if(found && !transport) throw std::runtime_error("aptX endpoint has no media transport");
    if(found) caps=result;
    return found;
}
AptxConfiguration chooseAptx(const AptxCaps &caps,unsigned preferredRate) {
    if(!(caps.modes&2)) throw std::runtime_error("aptX stereo is unavailable");
    if(preferredRate!=44100 && preferredRate!=48000) throw std::runtime_error("unsupported requested aptX rate");
    const std::array<unsigned,2> rates={preferredRate,preferredRate==44100?48000u:44100u};
    for(unsigned rate:rates) {
        uint8_t bit=rate==44100?2:1;
        if(caps.rates&bit) return {rate,uint8_t(bit<<4|2),caps.delayReporting};
    }
    throw std::runtime_error("no common aptX sample rate");
}
Bytes configurationPayload(uint8_t remoteSeid,uint8_t localSeid,const AptxConfiguration &config) {
    if(!remoteSeid || remoteSeid>62 || !localSeid || localSeid>62) throw std::runtime_error("invalid SEID");
    uint8_t expected=config.rate==44100?0x22:config.rate==48000?0x12:0;
    if(!expected || config.value!=expected) throw std::runtime_error("invalid aptX configuration");
    Bytes bytes={uint8_t(remoteSeid<<2),uint8_t(localSeid<<2),1,0,7,9,0,0xff,0x4f,0,0,0,1,0,expected};
    if(config.delayReporting) bytes.insert(bytes.end(),{8,0});
    return bytes;
}
Bytes signal(uint8_t label,uint8_t type,uint8_t id,const Bytes &payload) {
    if(label>15 || type>3 || !id || id>0x3f) throw std::runtime_error("invalid AVDTP signaling header");
    Bytes bytes={uint8_t(label<<4|type),id};bytes.insert(bytes.end(),payload.begin(),payload.end());return bytes;
}
Bytes acceptedPayload(const Bytes &packet,uint8_t label,uint8_t id) {
    if(packet.size()<2 || packet[0]>>4!=label || packet[1]!=id || (packet[0]&12))
        throw std::runtime_error("unexpected or fragmented AVDTP response");
    if((packet[0]&3)!=2) throw std::runtime_error("AVDTP command rejected");
    return Bytes(packet.begin()+2,packet.end());
}
SourceReply sourceCommand(const Bytes &p,bool configured,bool active,const Bytes &sourceCaps,const Bytes &sourceConfig) {
    if(p.size()<2 || (p[0]&15)!=0 || (p[1]&0xc0))
        throw std::runtime_error("invalid or fragmented AVDTP source command");
    uint8_t id=p[1],label=p[0]>>4;
    auto reply=[&](uint8_t type,Bytes body,SourceAction action=SourceAction::None) {
        return SourceReply{signal(label,type,id,body),action};
    };
    auto reject=[&](uint8_t error) {
        // Start/Suspend reject includes the first failing SEID.
        return reply(3,(id==7 || id==9)?Bytes{uint8_t(p.size()>2?p[2]:0),error}:Bytes{error});
    };
    if(id==1) {
        if(p.size()!=2)return reject(0x11); // BAD_LENGTH
        return reply(2,{uint8_t(configured?6:4),0});
    }
    if(id==2 || id==12 || id==4 || id==7 || id==8 || id==9 || id==10 || id==13) {
        if(p.size()!=(id==13?5u:3u))return reject(0x11);
        if(p[2]!=4)return reject(0x12); // BAD_ACP_SEID
    }
    if(id==2 || id==12) {
        Bytes caps=sourceCaps.empty()?Bytes{1,0,7,9,0,0xff,0x4f,0,0,0,1,0,0x32}:sourceCaps;
        if(id==12)caps.insert(caps.end(),{8,0});
        return reply(2,caps);
    }
    if(id==4) {
        if(!configured)return reject(0x31);
        return reply(2,sourceConfig.empty()?Bytes{1,0,7,9,0,0xff,0x4f,0,0,0,1,0,0x22}:sourceConfig);
    }
    if(id==13) return configured?reply(2,{}):reject(0x31);
    if(id==7 || id==9 || id==8 || id==10) {
        if(!configured || (id==7 && active) || (id==9 && !active))return reject(0x31);
        return reply(2,{},id==7?SourceAction::Start:id==9?SourceAction::Suspend:SourceAction::Close);
    }
    if(id==3 || id==5)return reply(3,{0,0x31});
    if(id==6 || id==11)return reject(0x31);
    return reply(1,{}); // General Reject: unsupported signal identifier.
}
std::vector<Bytes> packetizeClassic(const Bytes &encoded,size_t mtu) {
    if(mtu<4 || encoded.size()%4) throw std::runtime_error("invalid aptX media frame or MTU");
    mtu-=mtu%4;
    std::vector<Bytes> packets;
    for(size_t i=0;i<encoded.size();i+=mtu)
        packets.emplace_back(encoded.begin()+i,encoded.begin()+std::min(i+mtu,encoded.size()));
    return packets;
}
}
