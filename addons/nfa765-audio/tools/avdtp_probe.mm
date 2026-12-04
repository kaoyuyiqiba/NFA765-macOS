#import <Foundation/Foundation.h>
#import <IOBluetooth/IOBluetooth.h>
#include "Avdtp.h"
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <chrono>

@interface ProbeDelegate : NSObject <IOBluetoothL2CAPChannelDelegate> {
@public
    dispatch_semaphore_t response;
    dispatch_semaphore_t opening;
    std::mutex lock;
    nfa::Bytes packet;
    bool closed;
    IOReturn openStatus;
}
@end
@implementation ProbeDelegate
- (instancetype)init { if((self=[super init])) {response=dispatch_semaphore_create(0);opening=dispatch_semaphore_create(0);closed=false;openStatus=kIOReturnNotReady;} return self; }
- (void)l2capChannelOpenComplete:(IOBluetoothL2CAPChannel *)channel status:(IOReturn)status {
    (void)channel;openStatus=status;dispatch_semaphore_signal(opening);
}
- (void)l2capChannelData:(IOBluetoothL2CAPChannel *)channel data:(void *)data length:(size_t)length {
    (void)channel;
    const auto *bytes=static_cast<const uint8_t *>(data);
    std::printf("RX");for(size_t i=0;i<length;i++)std::printf(" %02x",bytes[i]);std::puts("");
    // Accept delay reports without changing stream configuration.
    if(length>=2 && (bytes[0]&15)==0 && bytes[1]==0x0d) {
        uint8_t reply[]={uint8_t(bytes[0]|2),0x0d};[channel writeSync:reply length:2];return;
    }
    std::lock_guard<std::mutex> guard(lock);packet.assign(bytes,bytes+length);dispatch_semaphore_signal(response);
}
- (void)l2capChannelClosed:(IOBluetoothL2CAPChannel *)channel {
    (void)channel;
    std::lock_guard<std::mutex> guard(lock);closed=true;dispatch_semaphore_signal(response);std::puts("Channel closed");
}
@end

static void success(IOReturn result,const char *action) {
    if(result) throw std::runtime_error(std::string(action)+": IOReturn "+std::to_string(unsigned(result)));
}
static nfa::Bytes exchange(IOBluetoothL2CAPChannel *channel,ProbeDelegate *delegate,uint8_t id,const nfa::Bytes &payload={}) {
    static uint8_t label=0;label=uint8_t((label+1)&15);
    auto command=nfa::signal(label,0,id,payload);
    std::printf("TX");for(uint8_t byte:command)std::printf(" %02x",byte);std::puts("");
    success([channel writeSync:command.data() length:UInt16(command.size())],"write AVDTP");
    if(dispatch_semaphore_wait(delegate->response,dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC)))
        throw std::runtime_error("AVDTP response timeout");
    std::lock_guard<std::mutex> guard(delegate->lock);
    if(delegate->closed) throw std::runtime_error("AVDTP channel closed by peer");
    return nfa::acceptedPayload(delegate->packet,label,id);
}

static int probe(NSString *address,bool disconnect,bool configure) {
    @autoreleasepool {
        IOBluetoothDevice *device=[IOBluetoothDevice deviceWithAddressString:address];
        if(!device || ![device isPaired]) {std::fprintf(stderr,"Target must already be paired\n");return 1;}
        ProbeDelegate *delegate=[[ProbeDelegate alloc] init];
        IOBluetoothL2CAPChannel *channel=nil;
        bool configured=false;
        bool opened=false;
        uint8_t selected=0;
        int result=1;
        try {
            std::printf("Target %s connected=%d\n",[[device name] UTF8String],int([device isConnected]));
            if([device isConnected]) {
                if(!disconnect) throw std::runtime_error("Native connection is active; explicit --disconnect is required");
                success([device closeConnection],"disconnect native profiles for isolated test");
                std::this_thread::sleep_for(std::chrono::milliseconds(800));
            }
            success([device openL2CAPChannelAsync:&channel withPSM:0x19 delegate:delegate],"start AVDTP PSM 0x19 open");
            if(dispatch_semaphore_wait(delegate->opening,dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC)))
                throw std::runtime_error("AVDTP channel open callback timeout");
            success(delegate->openStatus,"open AVDTP PSM 0x19");
            opened=true;
            std::printf("AVDTP signaling channel opened, outgoing MTU=%u\n",unsigned([channel outgoingMTU]));
            auto endpoints=nfa::parseEndpoints(exchange(channel,delegate,1));
            nfa::AptxConfiguration config{};
            for(const auto &endpoint:endpoints) {
                std::printf("Endpoint SEID=%u sink=%d inUse=%d mediaType=%u\n",endpoint.seid,endpoint.sink,endpoint.inUse,endpoint.mediaType);
                if(!endpoint.sink || endpoint.mediaType || endpoint.inUse)continue;
                auto bytes=exchange(channel,delegate,2,{uint8_t(endpoint.seid<<2)});
                nfa::AptxCaps caps{};
                if(nfa::parseAptxCaps(bytes,caps)) {
                    config=nfa::chooseAptx(caps);selected=endpoint.seid;
                    std::printf("Classic aptX supported: SEID=%u rate=%u stereo, caps rates=0x%x modes=0x%x\n",selected,config.rate,caps.rates,caps.modes);
                    break;
                }
            }
            if(!selected)throw std::runtime_error("No available classic aptX endpoint found");
            if(configure) {
                exchange(channel,delegate,3,nfa::configurationPayload(selected,1,config));configured=true;
                std::puts("aptX SetConfiguration ACCEPTED by headset");
                auto actual=exchange(channel,delegate,4,{uint8_t(selected<<2)});
                nfa::AptxCaps confirmed{};
                if(!nfa::parseAptxCaps(actual,confirmed) || confirmed.rates!=(config.value>>4) || confirmed.modes!=2)
                    throw std::runtime_error("Headset configuration readback mismatch");
                std::puts("aptX GetConfiguration readback VERIFIED");
            }
            result=0;
        } catch(const std::exception &error) { std::fprintf(stderr,"ERROR: %s\n",error.what()); }
        if(configured) {
            try {exchange(channel,delegate,10,{uint8_t(selected<<2)});std::puts("Test stream aborted and released");}
            catch(const std::exception &error) {std::fprintf(stderr,"Abort cleanup: %s\n",error.what());result=1;}
        }
        if(channel) { [channel setDelegate:nil];[channel closeChannel]; }
        // Release only the isolated test connection; native reconnection is separate.
        if(opened && [device isConnected]) [device closeConnection];
        return result;
    }
}
int main(int argc,char **argv) {
    if(argc<2) {std::fprintf(stderr,"usage: avdtp_probe ADDRESS [--disconnect] [--configure]\n");return 2;}
    bool disconnect=false,configure=false;
    for(int i=2;i<argc;i++) {
        if(std::string(argv[i])=="--disconnect")disconnect=true;
        else if(std::string(argv[i])=="--configure")configure=true;
        else return 2;
    }
    NSString *address=[NSString stringWithUTF8String:argv[1]];
    setvbuf(stdout,nullptr,_IOLBF,0);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{exit(probe(address,disconnect,configure));});
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,25*NSEC_PER_SEC),dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        std::fprintf(stderr,"Probe reached 25-second deadline\n");_Exit(124);
    });
    dispatch_main();
}
