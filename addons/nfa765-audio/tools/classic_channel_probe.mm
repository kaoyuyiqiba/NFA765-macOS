// Research-only: Sequoia private CoreBluetooth channel API, no system patches.
#import <Foundation/Foundation.h>
#import <IOBluetooth/IOBluetooth.h>
#import <CoreBluetooth/CoreBluetooth.h>
#include "Avdtp.h"
#include "Media.h"
#include "BridgeOwner.h"
#include "StreamingMedia.h"
#ifdef NFA_CODEC_LHDC
#include "Lhdc.h"
#include "LhdcEncoder.h"
#endif
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <sys/socket.h>
#include <poll.h>
#include <unistd.h>
#include <cerrno>
#include <mach/mach_time.h>
#include <pthread/qos.h>
#include <csignal>
#include <mach/thread_policy.h>

extern NSString *const CBManagerIsIOBluetoothShim;
static volatile sig_atomic_t stopping=0;
static std::atomic<bool> streaming{false};
static std::atomic<bool> startedOnce{false};
static void stopSignal(int){stopping=1;}
struct MediaScheduling {
    thread_port_t thread=mach_thread_self();
    MediaScheduling() {
        mach_timebase_info_data_t s{};mach_timebase_info(&s);
        auto ticks=[&](uint64_t ns){return uint32_t(ns*s.denom/s.numer);};
        thread_time_constraint_policy_data_t policy{ticks(10000000),ticks(2000000),ticks(8000000),true};
        kern_return_t result=thread_policy_set(thread,THREAD_TIME_CONSTRAINT_POLICY,reinterpret_cast<thread_policy_t>(&policy),THREAD_TIME_CONSTRAINT_POLICY_COUNT);
        printf("Media time-constraint scheduling status=%d\n",result);
    }
    ~MediaScheduling() {
        thread_standard_policy_data_t policy{};
        thread_policy_set(thread,THREAD_STANDARD_POLICY,reinterpret_cast<thread_policy_t>(&policy),THREAD_STANDARD_POLICY_COUNT);
        mach_port_deallocate(mach_task_self(),thread);
    }
};
struct BridgeHeartbeat {
    nfa::SharedAudio &ring;
    std::atomic<bool> alive{true};
    std::thread worker;
    explicit BridgeHeartbeat(nfa::SharedAudio &value):ring(value),worker([this] {
        while(alive.load()) {
            ring.heartbeat.store(mach_continuous_time(),std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }){}
    ~BridgeHeartbeat(){alive.store(false);worker.join();}
};

@interface CBClassicManager : NSObject
- (id)initWithQueue:(dispatch_queue_t)queue options:(NSDictionary *)options;
- (id)retrievePeerWithAddress:(NSString *)address;
- (NSInteger)powerState;
- (NSInteger)state;
- (void)cancelPeerConnection:(id)peer;
- (void)connectPeer:(id)peer options:(NSDictionary *)options;
@end
@interface NSObject (NfaClassicResearch)
+ (id)sharedInstance;
- (id)classicPeer;
- (void)setConnectL2CAPCallback:(void (^)(id,NSInteger))callback;
- (void)openL2CAPChannel:(uint16_t)psm;
- (void)sendMsg:(int)message requiresConnected:(BOOL)connected args:(NSDictionary *)args;
- (void)closeL2CAPChannel:(uint16_t)cid;
- (uint16_t)cid;
- (uint16_t)outgoingMTU;
- (BOOL)isPacketBased;
- (int)socketFD;
- (id)peer;
- (id)manager;
- (void)setManager:(id)manager;
- (id)channelWithPSM:(uint16_t)psm;
- (uint32_t)getConnectedServices;
- (void)readPacketsWithCompletionHandler:(void (^)(NSArray<NSData *> *,NSError *))handler;
- (void)sendData:(NSData *)data withCompletion:(void (^)(NSError *,uint16_t,BOOL))completion;
@end

struct Pipe {
    id channel=nil;
    int fd=-1;
    dispatch_semaphore_t received=dispatch_semaphore_create(0);
    std::mutex mutex;
    std::deque<nfa::Bytes> packets;
    bool closed=false;
    bool explicitPackets=false;
    void attach(id value) {
        channel=value;
        if([channel isPacketBased])return;
        fd=dup([channel socketFD]);
        if(fd<0)throw std::runtime_error("channel socket unavailable");
        int noSignal=1;setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&noSignal,sizeof(noSignal));
        int flags=fcntl(fd,F_GETFL,0);
        if(flags<0 || fcntl(fd,F_SETFL,flags|O_NONBLOCK))throw std::runtime_error("cannot set channel nonblocking");
        sockaddr_storage local{};socklen_t length=sizeof(local);
        if(!getsockname(fd,reinterpret_cast<sockaddr *>(&local),&length))printf("Channel socket family=%u\n",unsigned(local.ss_family));
    }
    void read() {
        [channel readPacketsWithCompletionHandler:^(NSArray<NSData *> *items,NSError *error) {
            std::lock_guard<std::mutex> guard(mutex);
            if(error || !items.count)closed=true;
            for(NSData *data in items) {
                const uint8_t *bytes=static_cast<const uint8_t *>(data.bytes);
                packets.emplace_back(bytes,bytes+data.length);
            }
            dispatch_semaphore_signal(received);
        }];
    }
    void send(const nfa::Bytes &bytes) {
        if(fd>=0 && !explicitPackets) {
            size_t offset=0;auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(500);
            while(offset<bytes.size()) {
                ssize_t count=::write(fd,bytes.data()+offset,bytes.size()-offset);
                if(count>0) {offset+=size_t(count);continue;}
                if(count<0 && errno==EINTR)continue;
                if(count<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) {
                    if(std::chrono::steady_clock::now()>deadline)throw std::runtime_error("channel backpressure exceeded 500 ms");
                    pollfd item{fd,POLLOUT,0};
                    int ready=poll(&item,1,20);
                    if(ready<0 && errno!=EINTR)throw std::runtime_error("channel write poll failed");
                    if(item.revents&(POLLHUP|POLLERR|POLLNVAL))throw std::runtime_error("channel closed during write");
                    continue;
                }
                throw std::runtime_error("channel write failed: "+std::to_string(errno));
            }
            return;
        }
        NSData *data=[NSData dataWithBytes:bytes.data() length:bytes.size()];
        dispatch_semaphore_t sent=dispatch_semaphore_create(0);
        __block NSError *sendError=nil;
        __block uint16_t written=0;
        [channel sendData:data withCompletion:^(NSError *error,uint16_t length,BOOL) {
            sendError=error;written=length;dispatch_semaphore_signal(sent);
        }];
        if(dispatch_semaphore_wait(sent,dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC)))
            throw std::runtime_error("packet send completion timeout");
        if(sendError)throw std::runtime_error(sendError.description.UTF8String);
        if(written!=bytes.size())throw std::runtime_error("packet API short write: "+std::to_string(written));
    }
    nfa::Bytes receive() {
        if(fd>=0) {
            pollfd item{fd,POLLIN,0};
            if(::poll(&item,1,5000)<=0)throw std::runtime_error("socket receive timeout");
            nfa::Bytes packet(65535);
            ssize_t length=::recv(fd,packet.data(),packet.size(),MSG_DONTWAIT);
            if(length<=0)throw std::runtime_error("socket closed or receive failed");
            packet.resize(size_t(length));return packet;
        }
        for(;;) {
            {
                std::lock_guard<std::mutex> guard(mutex);
                if(!packets.empty()) {auto packet=packets.front();packets.pop_front();return packet;}
                if(closed)throw std::runtime_error("channel closed or packet read failed");
            }
            read();
            if(dispatch_semaphore_wait(received,dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC)))
                throw std::runtime_error("packet receive timeout");
        }
    }
};
static id openChannel(id peer,bool packetMode) {
    __block id opened=nil;
    __block NSInteger error=0;
    auto opening=dispatch_semaphore_create(0);
    [peer setConnectL2CAPCallback:^(id channel,NSInteger status) {
        opened=channel;error=status;dispatch_semaphore_signal(opening);
    }];
    if(packetMode)
        [peer sendMsg:0x1d requiresConnected:YES args:@{
            @"kCBMsgArgPSM":@0x19,
            @"kCBMsgArgOptions":@{@"kCBManagerRequiresPacketBasedLEL2CAPInterface":@YES}
        }];
    else [peer openL2CAPChannel:0x19];
    bool timedOut=dispatch_semaphore_wait(opening,dispatch_time(DISPATCH_TIME_NOW,12*NSEC_PER_SEC));
    [peer setConnectL2CAPCallback:nil];
    if(timedOut || !opened || error)
        throw std::runtime_error("L2CAP open failed or timed out: "+std::to_string(error));
    printf("Channel CID=%u MTU=%u packetBased=%d\n",[opened cid],[opened outgoingMTU],int([opened isPacketBased]));
    return opened;
}
static bool sourceConfigured=false,sourceActive=false;
static nfa::Bytes sourceCaps,sourceConfig;
static nfa::SourceAction respondSource(Pipe &pipe,const nfa::Bytes &packet) {
    printf("SOURCE RX");for(auto byte:packet)printf(" %02x",byte);puts("");
    auto reply=nfa::sourceCommand(packet,sourceConfigured,sourceActive,sourceCaps,sourceConfig);
    pipe.send(reply.packet);
    if(reply.action==nfa::SourceAction::Start)sourceActive=true;
    if(reply.action==nfa::SourceAction::Suspend)sourceActive=false;
    return reply.action;
}
static nfa::Bytes exchange(Pipe &pipe,uint8_t id,const nfa::Bytes &payload={}) {
    static uint8_t label=0;label=(label+1)&15;
    auto command=nfa::signal(label,0,id,payload);
    printf("TX");for(auto byte:command)printf(" %02x",byte);puts("");pipe.send(command);
    for(unsigned guard=0;guard<12;guard++) {
        auto packet=pipe.receive();printf("RX");for(auto byte:packet)printf(" %02x",byte);puts("");
        if(packet.size()>=2 && (packet[0]&15)==0) {
            if(respondSource(pipe,packet)!=nfa::SourceAction::None)
                throw std::runtime_error("remote stream state changed during transaction");
            continue;
        }
        auto result=nfa::acceptedPayload(packet,label,id);
        if(id==3)sourceConfigured=true;
        if(id==7)sourceActive=true;
        if(id==9)sourceActive=false;
        if(id==8 || id==10){sourceConfigured=false;sourceActive=false;}
        return result;
    }
    throw std::runtime_error("too many unsolicited commands");
}
static bool sendBridge(Pipe &media,Pipe &signaling,unsigned rate,size_t mtu,uint8_t selected) {
    if(rate!=44100)throw std::runtime_error("native audio bridge currently requires 44100 Hz");
    std::string lockPath=std::string(NSTemporaryDirectory().UTF8String)+
#ifdef NFA_CODEC_LHDC
        "nfa765-lhdc-audio.lock";
#else
        "nfa765-aptx-audio.lock";
#endif
    nfa::BridgeOwner owner(lockPath);auto &ring=owner.get();
    BridgeHeartbeat heartbeat(ring);
#ifdef NFA_CODEC_LHDC
    nfa::LhdcEncoder encoder(1,rate,5,mtu-14);
    nfa::LhdcPacketizer packetizer(arc4random());
    size_t frames=encoder.frames();
#else
    size_t frames=std::min(mtu/4*4,2*nfa::mediaPayloadSize(rate,mtu));
    nfa::StreamingEncoder encoder;
#endif
    std::vector<float> samples(frames*2);
    MediaScheduling scheduling;
    mach_timebase_info_data_t scale{};mach_timebase_info(&scale);
    uint64_t start=mach_absolute_time(),epochFrames=0;
    uint64_t sent=0,packets=0,pcmFrames=0,idleFrames=0;double worstLate=0;
    bool wasRunning=false,active=true;unsigned prefill=0;
    double maxPoll=0,maxWait=0,maxPCM=0,maxEncode=0,maxSend=0;
    uint64_t reportAt=0;
    auto millis=[&](uint64_t t){return double(t)*scale.numer/scale.denom/1e6;};
    ring.heartbeat.store(mach_continuous_time(),std::memory_order_release);
    ring.streamState.store(1);
    ring.ready.store(1,std::memory_order_release);streaming.store(true);startedOnce.store(true);
    puts("BRIDGE_READY: native CoreAudio " NFA_CODEC_LABEL " output is available");
    try {
        while(!stopping) {
            uint64_t beforePoll=mach_absolute_time();
            pollfd fds[]={{media.fd,POLLOUT,0},{signaling.fd,POLLIN,0}};
            if(poll(fds,2,0)<0 && errno!=EINTR)throw std::runtime_error("media socket poll failed");
            if((fds[0].revents|fds[1].revents)&(POLLERR|POLLHUP|POLLNVAL))throw std::runtime_error("Bluetooth transport disconnected");
            if(fds[1].revents&POLLIN) {
                auto command=signaling.receive();
                auto action=respondSource(signaling,command);
                if(action==nfa::SourceAction::Close)
                    throw std::runtime_error("remote closed or aborted stream; reconnect required");
                if(action==nfa::SourceAction::Suspend) {active=false;ring.streamState.store(0);}
                if(action==nfa::SourceAction::Start) {
                    active=true;start=mach_absolute_time();epochFrames=0;idleFrames=0;wasRunning=false;
                    ring.streamState.store(1);
                }
            }
            maxPoll=std::max(maxPoll,millis(mach_absolute_time()-beforePoll));
            bool running=ring.ioRunning.load(std::memory_order_acquire);
            if(!active) {
                if(!running) {std::this_thread::sleep_for(std::chrono::milliseconds(20));continue;}
                ring.streamState.store(2);
                exchange(signaling,7,{uint8_t(selected<<2)});
                active=true;start=mach_absolute_time();epochFrames=0;idleFrames=0;wasRunning=false;
                ring.streamState.store(1);
                puts("BRIDGE RESUMED: remote Start accepted before native PCM begins");
            }
            uint64_t deadline=start+uint64_t(nfa::mediaTime(epochFrames,rate).count())*scale.denom/scale.numer;
            uint64_t beforeWait=mach_absolute_time();
            if(beforeWait<deadline)mach_wait_until(deadline);
            uint64_t afterWait=mach_absolute_time();
            maxWait=std::max(maxWait,millis(afterWait-beforeWait));
            double late=afterWait>deadline?millis(afterWait-deadline):0;
            worstLate=std::max(worstLate,late);
            if(late>1000)throw std::runtime_error("audio bridge missed media deadline: "+std::to_string(late)+" ms");
            if(late>50 && afterWait>reportAt) {
                printf("BRIDGE delay=%.3f ms io=%d maxStages poll=%.3f wait=%.3f pcm=%.3f encode=%.3f send=%.3f ms\n",late,running,maxPoll,maxWait,maxPCM,maxEncode,maxSend);
                reportAt=afterWait+uint64_t(500000000)*scale.denom/scale.numer;
            }
            if(running && !wasRunning)prefill=std::max(1u,unsigned(rate/25/frames));
            wasRunning=running;
            std::fill(samples.begin(),samples.end(),0.f);
            if(prefill)prefill--;
            else if(running || ring.written.load(std::memory_order_acquire)>ring.consumed.load(std::memory_order_relaxed))
                pcmFrames+=nfa::popAudio(ring,samples.data(),frames);
            uint64_t afterPCM=mach_absolute_time();maxPCM=std::max(maxPCM,millis(afterPCM-afterWait));
            auto packet=encoder.encode(samples.data(),frames);
            uint64_t afterEncode=mach_absolute_time();maxEncode=std::max(maxEncode,millis(afterEncode-afterPCM));
#ifdef NFA_CODEC_LHDC
            auto mediaPackets=packetizer.packetize(packet,frames,mtu);
            for(const auto &p:mediaPackets)media.send(p);
#else
            media.send(packet);
#endif
            maxSend=std::max(maxSend,millis(mach_absolute_time()-afterEncode));
            sent+=frames;epochFrames+=frames;packets++;
            ring.heartbeat.store(mach_continuous_time(),std::memory_order_release);
            if(running || ring.written.load(std::memory_order_acquire)>ring.consumed.load(std::memory_order_relaxed))idleFrames=0;
            else idleFrames+=frames;
            if(idleFrames>=rate/2 && idleFrames-frames<rate/2) {
                ring.streamState.store(2);
                if(!ring.ioRunning.load()) {
                    exchange(signaling,9,{uint8_t(selected<<2)});
                    active=false;ring.streamState.store(0);
                    printf("BRIDGE IDLE frames=%llu pcm=%llu overruns=%llu underruns=%llu worstLate=%.3f ms\n",sent,pcmFrames,ring.overruns.load(),ring.underruns.load(),worstLate);
                } else ring.streamState.store(1);
            }
            if(packets%1000==0)printf("BRIDGE frames=%llu pcm=%llu overruns=%llu underruns=%llu worstLate=%.3f ms\n",sent,pcmFrames,ring.overruns.load(),ring.underruns.load(),worstLate);
        }
    } catch(...) {
        ring.ready.store(0,std::memory_order_release);streaming.store(false);
        ring.streamState.store(0);
        printf("BRIDGE FAILED frames=%llu pcm=%llu overruns=%llu underruns=%llu worstLate=%.3f ms\n",sent,pcmFrames,ring.overruns.load(),ring.underruns.load(),worstLate);
        throw;
    }
    ring.ready.store(0,std::memory_order_release);streaming.store(false);
    ring.streamState.store(0);
    printf("BRIDGE STOP frames=%llu pcm=%llu overruns=%llu underruns=%llu worstLate=%.3f ms\n",sent,pcmFrames,ring.overruns.load(),ring.underruns.load(),worstLate);
    return active;
}
static int run(NSString *address,bool configure,bool handoff,bool packetMode,bool playTone,bool bridge) {
    @autoreleasepool {
#ifdef NFA_CODEC_LHDC
        sourceCaps=nfa::lhdcServices({0x18,1,1,false});
#endif
        IOBluetoothDevice *device=[IOBluetoothDevice deviceWithAddressString:address];
        if(!device || !device.isPaired)return 2;
        // Handoff mode registers an application connection while the native
        // profiles are already up, then waits for their explicit UI release.
        // It never sends AVDTP commands while the native A2DP profile is active.
        id peer=[device classicPeer];
        CBClassicManager *manager=nil;
        if(handoff) {
            // A separate manager owns its peer and callbacks. Sharing the
            // IOBluetooth shim's peer allows it to replace channel callbacks.
            manager=[[NSClassFromString(@"CBClassicManager") alloc] initWithQueue:dispatch_get_main_queue() options:@{CBManagerIsIOBluetoothShim:@YES}];
            for(unsigned i=0;([manager powerState]!=2 || [manager state]!=CBManagerStatePoweredOn) && i<50;i++)
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            printf("Independent classic manager power=%ld framework state=%ld\n",long([manager powerState]),long([manager state]));
            if([manager state]!=CBManagerStatePoweredOn) {fputs("Classic manager is not ready\n",stderr);return 1;}
            peer=[manager retrievePeerWithAddress:address];
            if(!peer){fputs("Independent manager could not retrieve paired peer\n",stderr);return 1;}
            [manager connectPeer:peer options:@{}];
            puts("HANDOFF_READY: waiting for native Bluetooth UI disconnect");
            bool released=false,sawA2dp=false;
            uint32_t previous=UINT32_MAX;
            for(unsigned i=0;i<400;i++) {
                uint32_t services=[peer getConnectedServices];
                if(services!=previous)printf("Peer services=0x%08x\n",services);
                previous=services;
                sawA2dp|=(services&0x10)!=0;
                // CBClassicPeer returns profile flags only, without the ACL
                // bit used by CBDevice. Opening remains permission checked by
                // bluetoothd and fails if the actual ACL has already gone.
                if(sawA2dp && !(services&0x10)) {released=true;break;}
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            if(!released) {
                fputs("No isolated ACL handoff; native A2DP remains active or ACL is gone\n",stderr);
                [manager cancelPeerConnection:peer];return 1;
            }
        }
        // Otherwise native profiles must already be disconnected.
        for(unsigned i=0;!handoff && device.isConnected && i<50;i++)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if(!handoff && device.isConnected) {fputs("Disconnect native profiles in System Settings before this isolated probe\n",stderr);return 2;}
        if(![peer respondsToSelector:@selector(setConnectL2CAPCallback:)])return 2;
        id opened=nil,media=nil,mediaPeer=nil;
        CBClassicManager *mediaManager=nil;
        int result=1;
        uint8_t selected=0;bool configured=false;
        Pipe *pipe=new Pipe; // Retained through pending asynchronous callbacks until process exit.
        Pipe *mediaPipe=new Pipe;
        try {
            opened=openChannel(peer,packetMode);
            pipe->attach(opened);
            if(packetMode && ![opened isPacketBased])throw std::runtime_error("requested packet boundaries unavailable");
            if(![opened isPacketBased]) {
                int type=0;socklen_t size=sizeof(type);
                if(getsockopt(pipe->fd,SOL_SOCKET,SO_TYPE,&type,&size))throw std::runtime_error("socket type query failed");
                printf("Socket type=%d (stream=%d datagram=%d seqpacket=%d)\n",type,SOCK_STREAM,SOCK_DGRAM,SOCK_SEQPACKET);
                // The Apple legacy shim also writes raw bytes to this socket.
                // This serialized research probe validates each received message;
                // stream coalescing/fragmentation must be solved before production.
                if(type==SOCK_STREAM)puts("Research stream mode: serialized requests, no production packet framing");
            }
            auto endpoints=nfa::parseEndpoints(exchange(*pipe,1));
            nfa::AptxConfiguration config{};
#ifdef NFA_CODEC_LHDC
            nfa::LhdcCaps lhdcConfig{};
#endif
            for(auto endpoint:endpoints) {
                printf("Endpoint SEID=%u sink=%d inUse=%d\n",endpoint.seid,endpoint.sink,endpoint.inUse);
                if(!endpoint.sink || endpoint.inUse || endpoint.mediaType)continue;
                auto bytes=exchange(*pipe,2,{uint8_t(endpoint.seid<<2)});
#ifdef NFA_CODEC_LHDC
                nfa::LhdcCaps caps{};
                if(nfa::parseLhdcCaps(bytes,caps)) {
                    selected=endpoint.seid;lhdcConfig=nfa::chooseLhdc(caps);config.rate=44100;
                    sourceConfig=nfa::lhdcServices(lhdcConfig);break;
                }
#else
                nfa::AptxCaps caps{};
                if(nfa::parseAptxCaps(bytes,caps)) {selected=endpoint.seid;config=nfa::chooseAptx(caps);break;}
#endif
            }
            if(!selected)throw std::runtime_error("no available " NFA_CODEC_LABEL " sink endpoint");
            printf(NFA_CODEC_LABEL " endpoint %u, %u Hz\n",selected,config.rate);
            if(configure) {
#ifdef NFA_CODEC_LHDC
                exchange(*pipe,3,nfa::lhdcConfigurationPayload(selected,1,lhdcConfig));configured=true;
                puts("LHDC SetConfiguration ACCEPTED");
                auto actual=exchange(*pipe,4,{uint8_t(selected<<2)});nfa::LhdcCaps caps{};
                if(!nfa::parseLhdcCaps(actual,caps) || caps.format!=lhdcConfig.format ||
                   caps.features!=lhdcConfig.features || caps.split!=lhdcConfig.split)
                    throw std::runtime_error("LHDC configuration readback mismatch");
                puts("LHDC GetConfiguration VERIFIED: vendor=0x053a codec=0x4c32 44100Hz 24bit target=400000bps");
#else
                exchange(*pipe,3,nfa::configurationPayload(selected,1,config));configured=true;
                puts("aptX SetConfiguration ACCEPTED");
                auto actual=exchange(*pipe,4,{uint8_t(selected<<2)});nfa::AptxCaps caps{};
                if(!nfa::parseAptxCaps(actual,caps) || caps.rates!=(config.value>>4) || caps.modes!=2)
                    throw std::runtime_error("aptX configuration readback mismatch");
                puts("aptX GetConfiguration VERIFIED");
#endif
                if(playTone || bridge) {
                    auto encoded=playTone?nfa::encodeClassic(nfa::diagnosticTone(config.rate)):nfa::Bytes{};
                    exchange(*pipe,6,{uint8_t(selected<<2)});puts(NFA_CODEC_LABEL " Open ACCEPTED");
                    // The classic API permits one PSM per client session.
                    // AVDTP uses two channels on PSM 0x19, so media needs its
                    // own manager session. The existing ACL is reused without
                    // asking the system to reconnect native audio profiles.
                    mediaManager=[[NSClassFromString(@"CBClassicManager") alloc] initWithQueue:dispatch_get_main_queue() options:@{CBManagerIsIOBluetoothShim:@YES}];
                    for(unsigned i=0;([mediaManager powerState]!=2 || [mediaManager state]!=CBManagerStatePoweredOn) && i<50;i++)
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    printf("Media manager power=%ld framework state=%ld\n",long([mediaManager powerState]),long([mediaManager state]));
                    if([mediaManager state]!=CBManagerStatePoweredOn)throw std::runtime_error("media manager is not ready");
                    mediaPeer=[mediaManager retrievePeerWithAddress:address];
                    if(!mediaPeer)throw std::runtime_error("media peer unavailable");
                    media=openChannel(mediaPeer,false);mediaPipe->attach(media);
                    printf("Media channel peer=%s manager=%s\n",object_getClassName([media peer]),object_getClassName([media manager]));
                    puts("Media: nonblocking channel write (legacy stream API)");
                    auto packets=nfa::packetizeClassic(encoded,nfa::mediaPayloadSize(config.rate,[media outgoingMTU]));
                    exchange(*pipe,7,{uint8_t(selected<<2)});puts(NFA_CODEC_LABEL " Start ACCEPTED");
                    bool needSuspend=true;
                    if(bridge)needSuspend=sendBridge(*mediaPipe,*pipe,config.rate,[media outgoingMTU],selected);
                    else {
                    mach_timebase_info_data_t scale{};mach_timebase_info(&scale);
                    uint64_t start=mach_absolute_time();
                    size_t sent=0;double worstLate=0;
                    for(const auto &packet:packets) {
                        uint64_t deadline=start+uint64_t(nfa::mediaTime(sent,config.rate).count())*scale.denom/scale.numer;
                        mach_wait_until(deadline);
                        double late=double(mach_absolute_time()-deadline)*scale.numer/scale.denom/1e6;
                        worstLate=std::max(worstLate,late);
                        if(late>100)throw std::runtime_error("media sender missed deadline: "+std::to_string(late)+" ms");
                        mediaPipe->send(packet);sent+=packet.size();
                    }
                    mach_wait_until(start+uint64_t(nfa::mediaTime(sent,config.rate).count()+250000000)*scale.denom/scale.numer);
                    printf("aptX MEDIA SENT bytes=%zu packets=%zu duration=%.4f seconds worstLate=%.3f ms\n",sent,packets.size(),double(sent)/config.rate,worstLate);
                    }
                    if(needSuspend){exchange(*pipe,9,{uint8_t(selected<<2)});puts(NFA_CODEC_LABEL " Suspend ACCEPTED");}
                }
            }
            result=0;
        } catch(const std::exception &e) {fprintf(stderr,"ERROR: %s\n",e.what());}
        if(configured)try {exchange(*pipe,10,{uint8_t(selected<<2)});puts("Stream aborted");}catch(...){result=1;}
        if(media)[mediaPeer closeL2CAPChannel:[media cid]];
        if(mediaPipe->fd>=0) {close(mediaPipe->fd);mediaPipe->fd=-1;}
        if(opened)[peer closeL2CAPChannel:[opened cid]];
        if(pipe->fd>=0) {close(pipe->fd);pipe->fd=-1;}
        if(manager)[manager cancelPeerConnection:peer];else [device closeConnection];
        // Let the close requests reach bluetoothd before process teardown.
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        return result;
    }
}
int main(int argc,char **argv) {
    if(argc<2 || argc>7)return 2;
    bool configure=false,handoff=false,packetMode=false,playTone=false,bridge=false;
    for(int i=2;i<argc;i++) {
        if(!strcmp(argv[i],"--configure"))configure=true;
        else if(!strcmp(argv[i],"--handoff"))handoff=true;
        else if(!strcmp(argv[i],"--packet-mode"))packetMode=true;
        else if(!strcmp(argv[i],"--play-tone")) {playTone=true;configure=true;}
        else if(!strcmp(argv[i],"--bridge")) {bridge=true;configure=true;}
        else return 2;
    }
    if(bridge && playTone)return 2;
#ifdef NFA_CODEC_LHDC
    // Live LHDC tests use the real native output and music, never aptX payloads.
    if(playTone)return 2;
#endif
    signal(SIGINT,stopSignal);signal(SIGTERM,stopSignal);
    setvbuf(stdout,nullptr,_IOLBF,0);
    NSString *address=[NSString stringWithUTF8String:argv[1]];
    std::thread([=]{
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE,0);
        id activity=[[NSProcessInfo processInfo] beginActivityWithOptions:NSActivityUserInitiated|NSActivityLatencyCritical reason:@"aptX media timing"];
        int result=run(address,configure,handoff,packetMode,playTone,bridge);
        [[NSProcessInfo processInfo] endActivity:activity];
        exit(result);
    }).detach();
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,50*NSEC_PER_SEC),dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{if(!bridge || !startedOnce.load())_Exit(124);});
    dispatch_main();
}
