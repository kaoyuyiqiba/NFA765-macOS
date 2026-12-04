#include "BridgeOwner.h"
#include <CoreAudio/AudioServerPlugIn.h>
#include <dlfcn.h>
#include <thread>
#include <cstdio>
#include <cstdlib>
static void check(bool ok,const char *why){if(!ok){fprintf(stderr,"FAIL: %s\n",why);exit(1);}}
static OSStatus changed(AudioServerPlugInHostRef,AudioObjectID,UInt32,const AudioObjectPropertyAddress *){return 0;}
#ifndef NFA_HAL_TEST_BUNDLE
#define NFA_HAL_TEST_BUNDLE "build/hal-test-plugin.bundle"
#endif
#define NFA_STRING_IMPL(x) #x
#define NFA_STRING(x) NFA_STRING_IMPL(x)
int main() {
    std::string path=std::string(getenv("TMPDIR")?getenv("TMPDIR"):"/tmp/")+"nfa765-aptx-audio.test.lock";
    nfa::BridgeOwner owner(path);auto &ring=owner.get();
    void *bundle=dlopen(NFA_HAL_TEST_BUNDLE,RTLD_NOW|RTLD_LOCAL);
    if(!bundle)fprintf(stderr,"%s\n",dlerror());check(bundle,"load bundle");
    auto factory=reinterpret_cast<void *(*)(CFAllocatorRef,CFUUIDRef)>(dlsym(bundle,NFA_STRING(NFA_AUDIO_FACTORY)));
    check(factory && !factory(nullptr,nullptr),"factory rejects wrong type");
    auto driver=static_cast<AudioServerPlugInDriverRef>(factory(nullptr,kAudioServerPlugInTypeUUID));check(driver,"factory interface");
    AudioServerPlugInHostInterface host{};host.PropertiesChanged=changed;
    check((*driver)->Initialize(driver,&host)==0,"initialize");
    auto listSize=[&] {
        AudioObjectPropertyAddress a{kAudioPlugInPropertyDeviceList,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};UInt32 size=999;
        check(!(*driver)->GetPropertyDataSize(driver,1,0,&a,0,nullptr,&size),"native device list query");return size;
    };
    check(listSize()==0,"no selectable device without live transport");
    auto get=[&](AudioObjectID id,AudioObjectPropertySelector sel,UInt32 capacity,void *value) {
        AudioObjectPropertyAddress a{sel,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};UInt32 bytes=0;
        return (*driver)->GetPropertyData(driver,id,0,&a,0,nullptr,capacity,&bytes,value);
    };
    auto set=[&](AudioObjectID id,AudioObjectPropertySelector sel,UInt32 size,const void *value) {
        AudioObjectPropertyAddress a{sel,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
        return (*driver)->SetPropertyData(driver,id,0,&a,0,nullptr,size,value);
    };
    UInt32 alive=1;check(!get(2,kAudioDevicePropertyDeviceIsAlive,sizeof(alive),&alive)&&!alive,"disconnected is unavailable");
    CFStringRef uid=nullptr,name=nullptr;
    check(!get(2,kAudioDevicePropertyDeviceUID,sizeof(uid),&uid) && CFEqual(uid,CFSTR(NFA_DEVICE_UID)),"codec-specific native UID");
    check(!get(2,kAudioObjectPropertyName,sizeof(name),&name) && CFEqual(name,CFSTR(NFA_DEVICE_NAME)),"codec-specific native name");
    CFRelease(uid);CFRelease(name);
    check((*driver)->StartIO(driver,2,1)==kAudioHardwareNotRunningError,"disconnected StartIO rejected");
    AudioStreamBasicDescription fmt{};check(!get(3,kAudioStreamPropertyVirtualFormat,sizeof(fmt),&fmt),"stream format");
    check(fmt.mSampleRate==44100 && fmt.mChannelsPerFrame==2 && fmt.mBytesPerFrame==8 && fmt.mFormatFlags==kAudioFormatFlagsNativeFloatPacked,"native float stereo");
    Float64 wrongRate=48000;check(set(2,kAudioDevicePropertyNominalSampleRate,sizeof(wrongRate),&wrongRate)==kAudioDeviceUnsupportedFormatError,"reject unsupported rate");
    Float32 volume=1;check(!set(4,kAudioLevelControlPropertyScalarValue,sizeof(volume),&volume),"native volume set");
    ring.heartbeat=mach_continuous_time();ring.ready.store(1,std::memory_order_release);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    check(listSize()==sizeof(AudioObjectID),"live native device is published");
    check(!get(2,kAudioDevicePropertyDeviceIsAlive,sizeof(alive),&alive)&&alive,"negotiated transport alive");
    ring.streamState=0;
    std::thread remote([&] {
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(1);
        while(!ring.ioRunning.load() && std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));ring.streamState=1;
    });
    auto starting=std::chrono::steady_clock::now();
    check(!(*driver)->StartIO(driver,2,1)&&ring.ioRunning==1,"start audio");
    check(std::chrono::steady_clock::now()-starting>=std::chrono::milliseconds(50),"StartIO waits for remote Start before rendering PCM");
    remote.join();
    float pcm[]{.25,-.25,.5,-.5};
    AudioServerPlugInIOCycleInfo cycle{};
    check(!(*driver)->DoIOOperation(driver,2,3,1,kAudioServerPlugInIOOperationWriteMix,2,&cycle,pcm,nullptr),"mix callback");
    float out[4]{};check(nfa::popAudio(ring,out,2)==2 && out[0]==.25 && out[3]==-.5,"HAL to bridge PCM");
    UInt32 mute=1;check(!set(5,kAudioBooleanControlPropertyValue,sizeof(mute),&mute),"native mute");
    (*driver)->DoIOOperation(driver,2,3,1,kAudioServerPlugInIOOperationWriteMix,2,&cycle,pcm,nullptr);
    check(nfa::popAudio(ring,out,2)==2 && out[0]==0 && out[3]==0,"mute produces silence");
    Float64 sample1,sample2;UInt64 time1,time2,seed1,seed2;
    check(!(*driver)->GetZeroTimeStamp(driver,2,1,&sample1,&time1,&seed1),"first timestamp");
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    check(!(*driver)->GetZeroTimeStamp(driver,2,1,&sample2,&time2,&seed2)&&sample2>sample1&&time2>time1&&seed1==seed2,"timestamp progression");
    check(!(*driver)->StopIO(driver,2,1)&&ring.ioRunning==0,"stop audio");
    ring.ready=0;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    check(listSize()==0,"lost transport removes native output");
    puts("PASS isolated native HAL factory, format, alive gate, volume/mute, PCM bridge and clock");
    // Keep the bundle loaded: its status watcher runs until process exit.
}
