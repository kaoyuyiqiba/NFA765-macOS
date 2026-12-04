#include "Lhdc.h"
#include <cassert>
#include <cstdio>
using namespace nfa;
template<class F>void rejected(F f){bool failed=false;try{f();}catch(const std::runtime_error &){failed=true;}assert(failed);}
static uint32_t be32(const Bytes &b,size_t n){return uint32_t(b[n])<<24|uint32_t(b[n+1])<<16|uint32_t(b[n+2])<<8|b[n+3];}
static Bytes frame(size_t n) {
    Bytes b(n);for(size_t i=4;i<n;i++)b[i]=uint8_t(i*13);
    uint32_t h=0x4c800000|uint32_t(n<<8);for(unsigned i=0;i<4;i++)b[i]=uint8_t(h>>(i*8));return b;
}
int main() {
    const Bytes actual={1,0,7,11,0,0xff,0x3a,5,0,0,0x32,0x4c,0x3d,0x11,1,4,2,2,0};
    LhdcCaps caps{};assert(parseLhdcCaps(actual,caps));auto config=chooseLhdc(caps);
    assert(config.format==0x18 && config.features==0x11 && config.split==1);
    auto p=lhdcConfigurationPayload(11,1,config);
    assert(p[0]==44 && p[1]==4 && p.size()==17 && p[14]==0x18 && p[15]==0x11 && p[16]==1);
    auto parsed=lhdcServices(config);assert(parseLhdcCaps(parsed,caps));assert(caps.format==0x18);
    auto other=actual;other[10]=0x33;assert(!parseLhdcCaps(other,caps));
    for(size_t i=1;i<actual.size();i++) {
        Bytes b(actual.begin(),actual.begin()+i);
        try {LhdcCaps c{};if(parseLhdcCaps(b,c))assert(i>=15);}catch(const std::runtime_error &){}
    }
    rejected([&]{chooseLhdc({0x34,0x11,1,false});});
    rejected([&]{chooseLhdc({0x3d,0x12,1,false});});
    rejected([&]{chooseLhdc({0x3d,0x11,2,false});});
    rejected([&]{lhdcConfigurationPayload(0,1,config);});
    for(size_t mtu:{size_t(15),size_t(256),size_t(894),size_t(2048)}) {
        LhdcPacketizer packetizer(0x12345678,65535,0xffffff00,255);
        auto original=frame(1500);auto packets=packetizer.packetize(original,512,mtu);
        Bytes joined;uint16_t rtp=65535;uint8_t seq=255;
        for(size_t i=0;i<packets.size();i++) {
            const auto &b=packets[i];assert(b.size()<=mtu && b.size()>14);
            assert(b[0]==0x80 && b[1]==96 && ((b[2]<<8)|b[3])==rtp++);
            assert(be32(b,4)==0xffffff00 && be32(b,8)==0x12345678 && b[13]==seq++);
            uint8_t flag=packets.size()==1?5:i==0?0xc5:i==packets.size()-1?0xa1:0x81;
            assert(b[12]==flag);joined.insert(joined.end(),b.begin()+14,b.end());
        }
        assert(joined==original);
        auto next=packetizer.packetize(frame(12),512,mtu);
        assert(be32(next[0],4)==256 && next[0][13]==seq);
        rejected([&]{packetizer.packetize(original,512,14);});
        rejected([&]{packetizer.packetize(original,441,894);});
        original[1]^=1;rejected([&]{packetizer.packetize(original,512,894);});
    }
    auto services=lhdcServices(config);
    auto reply=sourceCommand({0x20,4,4},true,false,services,services);
    assert(reply.packet==signal(2,2,4,services));
    reply=sourceCommand({0x20,4,44},true,false,services,services);assert((reply.packet[0]&3)==3);
    puts("LHDC capabilities, readback, RTP fragmentation/reassembly, sequence wrap and timestamps passed");
}
