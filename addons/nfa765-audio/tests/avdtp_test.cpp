#include "Avdtp.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
static void require(bool ok,const char *reason) {if(!ok){std::fprintf(stderr,"FAIL: %s\n",reason);std::exit(1);}}
static void fails(const std::function<void()> &operation,const char *reason) {
    try {operation();} catch(const std::runtime_error &) {return;} require(false,reason);
}
int main() {
    using namespace nfa;
    auto endpoints=parseEndpoints({0x20,0x08,0x06,0x08});
    require(endpoints.size()==2 && endpoints[0].seid==8 && endpoints[0].sink && endpoints[1].inUse,"SEID decoding");
    fails([]{parseEndpoints({0x20});},"truncated discovery");
    fails([]{parseEndpoints({0,8});},"reserved SEID");
    AptxCaps caps{};
    Bytes capability={1,0,7,9,0,0xff,0x4f,0,0,0,1,0,0x32,8,0};
    require(parseAptxCaps(capability,caps),"classic aptX vendor codec recognized");
    auto c=chooseAptx(caps);require(c.rate==44100 && c.value==0x22 && c.delayReporting,"44.1k stereo negotiation");
    auto alternate=chooseAptx(caps,48000);require(alternate.rate==48000 && alternate.value==0x12,"48k negotiation");
    auto config=configurationPayload(8,1,c);
    require(config==Bytes({0x20,4,1,0,7,9,0,0xff,0x4f,0,0,0,1,0,0x22,8,0}),"configuration wire bytes");
    capability[6]=0xd7;require(!parseAptxCaps(capability,caps),"do not confuse aptX HD with classic");
    fails([]{AptxCaps c{2,1,false};chooseAptx(c);},"reject mono-only capability");
    fails([]{AptxCaps c{};parseAptxCaps({1,0,7,9,0,0xff,0x4f,0},c);},"truncated capability");
    auto command=signal(15,0,1);require(command==Bytes({0xf0,1}),"transaction label and command type");
    require(acceptedPayload({0xf2,1,0x20,8},15,1)==Bytes({0x20,8}),"accepted transaction");
    fails([]{acceptedPayload({0xe2,1},15,1);},"reject stale transaction");
    fails([]{acceptedPayload({0xf3,1,0x31},15,1);},"reject peer error");
    fails([]{acceptedPayload({0xf6,1,0},15,1);},"reject fragmented response until reassembly supported");
    require(sourceCommand({0x50,1},true,false).packet==Bytes({0x52,1,6,0}),"discover reports local in-use source");
    require(sourceCommand({0x50,13,4,0,150},true,false).packet==Bytes({0x52,13}),"delay report does not terminate idle session");
    require(sourceCommand({0x50,4,4},true,false).packet.back()==0x22,"configuration reports negotiated aptX");
    require(sourceCommand({0x50,9,4},true,true).action==SourceAction::Suspend,"remote suspend accepted");
    require(sourceCommand({0x50,7,4},true,false).action==SourceAction::Start,"remote start accepted");
    require(sourceCommand({0x50,8,4},true,true).action==SourceAction::Close,"remote close requests reconnect");
    require(sourceCommand({0x50,10,4},true,false).action==SourceAction::Close,"remote abort requests reconnect");
    require(sourceCommand({0x50,9,20},true,true).packet==Bytes({0x53,9,20,0x12}),"reject remote sink SEID as local source");
    require(sourceCommand({0x50,13,4},true,false).packet==Bytes({0x53,13,0x11}),"reject truncated delay report");
    Bytes data(2004);for(size_t i=0;i<data.size();i++)data[i]=uint8_t(i);
    auto packets=packetizeClassic(data,895);Bytes joined;
    for(const auto &p:packets){require(p.size()<=895 && p.size()%4==0,"MTU and frame alignment");joined.insert(joined.end(),p.begin(),p.end());}
    require(joined==data && packets.front().size()==892,"raw aptX packets contain no spurious RTP/SBC headers");
    fails([]{packetizeClassic({1,2,3},895);},"reject partial codec frame");
    std::puts("PASS AVDTP aptX capabilities/configuration/transactions/MTU packetization");
}
