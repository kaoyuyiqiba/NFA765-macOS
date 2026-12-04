#include "BridgeOwner.h"
#include "StreamingMedia.h"
#include "Media.h"
#include <thread>
#include <sys/wait.h>
#include <cstdio>
#include <cstdlib>
#include <limits>
static void check(bool ok,const char *why){if(!ok){fprintf(stderr,"FAIL: %s\n",why);exit(1);}}
int main() {
    using namespace nfa;
    auto ring=std::make_unique<SharedAudio>();
    std::vector<float> input(bridgeFrames*2,.5f),output(input.size());
    input[0]=std::numeric_limits<float>::quiet_NaN();input[1]=4;
    check(pushAudio(*ring,input.data(),bridgeFrames,.5f)==bridgeFrames,"fill ring");
    check(!pushAudio(*ring,input.data(),4,1) && ring->overruns==1,"bounded backpressure");
    check(popAudio(*ring,output.data(),bridgeFrames)==bridgeFrames,"drain ring");
    check(output[0]==0 && output[1]==1 && output[2]==.25f,"finite samples and gain clipping");
    check(!popAudio(*ring,output.data(),4) && ring->underruns==1,"underrun returns actual frames");
    for(unsigned i=0;i<1000;i++) {
        check(pushAudio(*ring,input.data(),440,1)==440,"wrap write");
        check(popAudio(*ring,output.data(),440)==440 && output[3]==.5f,"wrap read");
    }
    ring->heartbeat=mach_continuous_time();ring->ready=1;
    check(bridgeAlive(ring.get(),mach_continuous_time(),ticksPerSecond()),"live heartbeat");
    ring->heartbeat=1;check(!bridgeAlive(ring.get(),mach_continuous_time(),ticksPerSecond()),"stale heartbeat");
    auto pcm=diagnosticTone(44100);auto encoded=encodeClassic(pcm);
    check(encoded.size()==176400+92,"finite tone including codec drain");
    check(mediaPayloadSize(44100,894)==440 && mediaPayloadSize(48000,894)==480,"ten ms payloads");
    check(mediaTime(44100*60,44100)==std::chrono::seconds(60),"exact media clock");
    // Stateful streaming must match one encode call on the same quantized PCM.
    std::vector<float> signal(440*20*2);Bytes quantized(signal.size()*3);
    for(size_t i=0;i<signal.size();i++) {
        signal[i]=float(std::sin(double(i)*.1)*.2);
        int32_t v=int32_t(std::round(double(signal[i])*8388607.));
        for(unsigned b=0;b<3;b++)quantized[i*3+b]=uint8_t(uint32_t(v)>>(8*b));
    }
    StreamingEncoder encoder;Bytes streaming;
    for(size_t i=0;i<20;i++) {auto part=encoder.encode(signal.data()+i*880,440);streaming.insert(streaming.end(),part.begin(),part.end());}
    auto reference=encodeClassic(quantized);
    check(std::equal(streaming.begin(),streaming.end(),reference.begin()),"predictor continuity across chunks");
    // Exercise the same mapped atomics across processes, with a producer faster
    // than the consumer and many wraps. No system audio or Bluetooth is used.
    std::string path=std::string(getenv("TMPDIR")?getenv("TMPDIR"):"/tmp/")+"nfa765-aptx-audio.test.lock";
    BridgeOwner owner(path);auto &shared=owner.get();
    auto *mapped=mapBridge();check(mapped,"map bridge permissions and header");
    pid_t child=fork();check(child>=0,"fork");
    constexpr size_t total=500000;
    if(!child) {
        for(size_t i=0;i<total;) {
            float values[]{float(i%8192)/8192.f,-float(i%8192)/8192.f};
            if(pushAudio(*mapped,values,1,1))i++;else std::this_thread::yield();
        }
        _Exit(0);
    }
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(15);
    for(size_t i=0;i<total;) {
        float values[2];if(popAudio(shared,values,1)) {
            check(values[0]==float(i%8192)/8192.f && values[1]==-float(i%8192)/8192.f,"cross-process sequence integrity");i++;
        } else {check(std::chrono::steady_clock::now()<deadline,"cross-process deadline");std::this_thread::yield();}
    }
    int status=0;waitpid(child,&status,0);check(WIFEXITED(status)&&WEXITSTATUS(status)==0,"producer process");
    bool duplicate=false;try {BridgeOwner second(path);}catch(const std::runtime_error &){duplicate=true;}
    check(duplicate,"single consumer enforcement");
    puts("PASS ring bounds/wrap/gain/heartbeat, streaming continuity, cross-process audio queue and single sender");
}
