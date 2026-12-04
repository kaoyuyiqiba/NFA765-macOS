// Native CoreAudio output for the independent aptX transport. No Bluetooth
// APIs or encoders run in coreaudiod. The device is unavailable without a
// live negotiated transport heartbeat.
#include <CoreAudio/AudioServerPlugIn.h>
#include <CoreFoundation/CFPlugInCOM.h>
#include <dispatch/dispatch.h>
#include "AudioBridge.h"
#include <cstring>
#include <vector>
#include <mutex>
#include <thread>
#include <chrono>

namespace {
constexpr AudioObjectID plugin=1,device=2,stream=3,volume=4,mute=5;
constexpr double rate=44100;
AudioServerPlugInHostRef host=nullptr;
std::atomic<uint32_t> refs{1},clients{0};
std::atomic<uint64_t> anchor{0},seed{1};
std::atomic<float> level{.75f};
static_assert(std::atomic<float>::is_always_lock_free,"volume control must be lock-free");
std::atomic<bool> muted{false},alive{false},streamActive{true};
std::atomic<nfa::SharedAudio *> audio{nullptr};
double ticks=1;
dispatch_source_t watcher;
std::mutex lifecycle;
AudioServerPlugInDriverInterface table;
AudioServerPlugInDriverInterface *interface=&table;
AudioServerPlugInDriverRef driver=&interface;
bool valid(AudioObjectID object){return object>=plugin && object<=mute;}
AudioStreamBasicDescription format() {
    return {rate,kAudioFormatLinearPCM,kAudioFormatFlagsNativeFloatPacked,8,1,8,2,32,0};
}
void changed(AudioObjectID object,AudioObjectPropertySelector selector) {
    if(host) {AudioObjectPropertyAddress a{selector,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};host->PropertiesChanged(host,object,1,&a);}
}
HRESULT query(void *,REFIID uuid,LPVOID *result) {
    if(!result)return E_POINTER;
    *result=nullptr;CFUUIDRef id=CFUUIDCreateFromUUIDBytes(nullptr,uuid);
    bool matches=CFEqual(id,IUnknownUUID) || CFEqual(id,kAudioServerPlugInDriverInterfaceUUID);CFRelease(id);
    if(!matches)return E_NOINTERFACE;
    refs.fetch_add(1);*result=driver;return S_OK;
}
ULONG retain(void *){return refs.fetch_add(1)+1;}
ULONG release(void *){uint32_t r=refs.load();while(r && !refs.compare_exchange_weak(r,r-1)){}return r?r-1:0;}
OSStatus initialize(AudioServerPlugInDriverRef,AudioServerPlugInHostRef h) {
    host=h;ticks=nfa::ticksPerSecond();
    audio.store(nfa::mapBridge());
    alive.store(nfa::bridgeAlive(audio.load(),mach_continuous_time(),ticks));
    auto queue=dispatch_queue_create("org.nfa765.aptx.hal.status",DISPATCH_QUEUE_SERIAL);
    watcher=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,queue);
    dispatch_source_set_timer(watcher,DISPATCH_TIME_NOW,NSEC_PER_SEC/4,NSEC_PER_MSEC*20);
    dispatch_source_set_event_handler(watcher,^{
        auto *ring=audio.load();
        if(!ring) {ring=nfa::mapBridge();if(ring)audio.store(ring);}
        bool next=nfa::bridgeAlive(ring,mach_continuous_time(),ticks);
        if(alive.exchange(next)!=next) {
            changed(plugin,kAudioPlugInPropertyDeviceList);
            changed(plugin,kAudioObjectPropertyOwnedObjects);
        }
    });
    dispatch_resume(watcher);return 0;
}
OSStatus create(AudioServerPlugInDriverRef,CFDictionaryRef,const AudioServerPlugInClientInfo *,AudioObjectID *){return kAudioHardwareUnsupportedOperationError;}
OSStatus destroy(AudioServerPlugInDriverRef,AudioObjectID){return kAudioHardwareUnsupportedOperationError;}
OSStatus client(AudioServerPlugInDriverRef,AudioObjectID d,const AudioServerPlugInClientInfo *){return d==device?0:kAudioHardwareBadObjectError;}
OSStatus configure(AudioServerPlugInDriverRef,AudioObjectID d,UInt64,void *){return d==device?0:kAudioHardwareBadObjectError;}

OSStatus property(AudioObjectID object,const AudioObjectPropertyAddress *a,UInt32 qsize,const void *q,
                  UInt32 capacity,UInt32 *size,void *out) {
    if(!valid(object))return kAudioHardwareBadObjectError;
    if(!a || !size)return kAudioHardwareIllegalOperationError;
    *size=0;
    auto copy=[&](const void *data,UInt32 bytes)->OSStatus {
        *size=bytes;if(!out)return 0;
        if(capacity<bytes)return kAudioHardwareBadPropertySizeError;
        if(bytes)std::memcpy(out,data,bytes);return 0;
    };
    auto u32=[&](UInt32 value){return copy(&value,sizeof(value));};
    auto f32=[&](Float32 value){return copy(&value,sizeof(value));};
    auto f64=[&](Float64 value){return copy(&value,sizeof(value));};
    auto str=[&](CFStringRef value){if(out && capacity>=sizeof(value))CFRetain(value);return copy(&value,sizeof(value));};
    auto ids=[&](std::initializer_list<AudioObjectID> values){return copy(values.begin(),UInt32(values.size()*sizeof(AudioObjectID)));};
    bool input=a->mScope==kAudioObjectPropertyScopeInput;
    switch(a->mSelector) {
    case kAudioObjectPropertyBaseClass:return u32(object==plugin||object==device||object==stream?kAudioObjectClassID:object==volume?kAudioLevelControlClassID:kAudioBooleanControlClassID);
    case kAudioObjectPropertyClass:return u32(object==plugin?kAudioPlugInClassID:object==device?kAudioDeviceClassID:object==stream?kAudioStreamClassID:object==volume?kAudioVolumeControlClassID:kAudioMuteControlClassID);
    case kAudioObjectPropertyOwner:return u32(object==plugin?kAudioObjectUnknown:object==device?plugin:device);
    case kAudioObjectPropertyName:return str(object==volume?CFSTR("音量"):object==mute?CFSTR("静音"):CFSTR(NFA_DEVICE_NAME));
    case kAudioObjectPropertyManufacturer:return str(CFSTR(NFA_MANUFACTURER));
    case kAudioObjectPropertyOwnedObjects:
        if(object==plugin)return alive.load()?ids({device}):ids({});
        if(object==device)return input?ids({}):ids({stream,volume,mute});
        return ids({});
    default:break;
    }
    if(object==plugin)switch(a->mSelector) {
    case kAudioPlugInPropertyBundleID:return str(CFSTR(NFA_BUNDLE_ID));
    case kAudioPlugInPropertyDeviceList:return alive.load()?ids({device}):ids({});
    case kAudioPlugInPropertyTranslateUIDToDevice:
        if(!out){*size=sizeof(AudioObjectID);return 0;}
        if(qsize!=sizeof(CFStringRef) || !q || !*static_cast<const CFStringRef *>(q))return kAudioHardwareBadPropertySizeError;
        return u32(alive.load() && CFEqual(*static_cast<const CFStringRef *>(q),CFSTR(NFA_DEVICE_UID))?device:kAudioObjectUnknown);
    case kAudioPlugInPropertyResourceBundle:return str(CFSTR(""));
    default:break;
    }
    if(object==device)switch(a->mSelector) {
    case kAudioDevicePropertyDeviceUID:return str(CFSTR(NFA_DEVICE_UID));
    case kAudioDevicePropertyModelUID:return str(CFSTR(NFA_MODEL_UID));
    case kAudioDevicePropertyTransportType:return u32(kAudioDeviceTransportTypeBluetooth);
    case kAudioDevicePropertyRelatedDevices:return ids({device});
    case kAudioDevicePropertyClockDomain:return u32(0);
    case kAudioDevicePropertyDeviceIsAlive:return u32(nfa::bridgeAlive(audio.load(),mach_continuous_time(),ticks));
    case kAudioDevicePropertyDeviceIsRunning:return u32(clients.load()!=0);
    case kAudioDevicePropertyDeviceCanBeDefaultDevice:
    case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice:return u32(!input);
    case kAudioDevicePropertyLatency:
    case kAudioDevicePropertySafetyOffset:return u32(0);
    case kAudioDevicePropertyStreams:return input?ids({}):ids({stream});
    case kAudioObjectPropertyControlList:return input?ids({}):ids({volume,mute});
    case kAudioDevicePropertyNominalSampleRate:return f64(rate);
    case kAudioDevicePropertyAvailableNominalSampleRates:{AudioValueRange range{rate,rate};return copy(&range,sizeof(range));}
    case kAudioDevicePropertyIsHidden:return u32(0);
    case kAudioDevicePropertyZeroTimeStampPeriod:return u32(512);
    case kAudioDevicePropertyClockIsStable:return u32(1);
    case kAudioDevicePropertyPreferredChannelsForStereo:{UInt32 channels[]{1,2};return copy(channels,sizeof(channels));}
    case kAudioDevicePropertyPreferredChannelLayout:{AudioChannelLayout layout{};layout.mChannelLayoutTag=kAudioChannelLayoutTag_Stereo;return copy(&layout,offsetof(AudioChannelLayout,mChannelDescriptions));}
    default:break;
    }
    if(object==stream)switch(a->mSelector) {
    case kAudioStreamPropertyIsActive:return u32(streamActive.load());
    case kAudioStreamPropertyDirection:return u32(0);
    case kAudioStreamPropertyTerminalType:return u32(kAudioStreamTerminalTypeSpeaker);
    case kAudioStreamPropertyStartingChannel:return u32(1);
    case kAudioStreamPropertyLatency:return u32(0);
    case kAudioStreamPropertyVirtualFormat:
    case kAudioStreamPropertyPhysicalFormat:{auto f=format();return copy(&f,sizeof(f));}
    case kAudioStreamPropertyAvailableVirtualFormats:
    case kAudioStreamPropertyAvailablePhysicalFormats:{AudioStreamRangedDescription f{format(),{rate,rate}};return copy(&f,sizeof(f));}
    default:break;
    }
    if(object==volume || object==mute)switch(a->mSelector) {
    case kAudioControlPropertyScope:return u32(kAudioObjectPropertyScopeOutput);
    case kAudioControlPropertyElement:return u32(kAudioObjectPropertyElementMain);
    case kAudioBooleanControlPropertyValue:if(object==mute)return u32(muted.load());break;
    case kAudioLevelControlPropertyScalarValue:if(object==volume)return f32(level.load());break;
    case kAudioLevelControlPropertyDecibelValue:if(object==volume)return f32(level.load()*60-60);break;
    case kAudioLevelControlPropertyDecibelRange:if(object==volume){AudioValueRange range{-60,0};return copy(&range,sizeof(range));}break;
    case kAudioLevelControlPropertyConvertScalarToDecibels:
    case kAudioLevelControlPropertyConvertDecibelsToScalar:
        if(object==volume) {
            if(!out){*size=sizeof(Float32);return 0;}
            if(capacity<sizeof(Float32))return kAudioHardwareBadPropertySizeError;
            Float32 value=*static_cast<Float32 *>(out);
            return f32(a->mSelector==kAudioLevelControlPropertyConvertScalarToDecibels?std::clamp(value,0.f,1.f)*60-60:std::clamp((value+60)/60,0.f,1.f));
        }
        break;
    default:break;
    }
    return kAudioHardwareUnknownPropertyError;
}
Boolean has(AudioServerPlugInDriverRef,AudioObjectID o,pid_t,const AudioObjectPropertyAddress *a) {UInt32 s;return property(o,a,0,nullptr,0,&s,nullptr)==0;}
OSStatus settable(AudioServerPlugInDriverRef,AudioObjectID o,pid_t,const AudioObjectPropertyAddress *a,Boolean *result) {
    if(!result)return kAudioHardwareIllegalOperationError;
    UInt32 s;OSStatus status=property(o,a,0,nullptr,0,&s,nullptr);if(status)return status;
    *result=(o==volume && (a->mSelector==kAudioLevelControlPropertyScalarValue || a->mSelector==kAudioLevelControlPropertyDecibelValue)) ||
            (o==mute && a->mSelector==kAudioBooleanControlPropertyValue) ||
            (o==stream && (a->mSelector==kAudioStreamPropertyIsActive || a->mSelector==kAudioStreamPropertyVirtualFormat || a->mSelector==kAudioStreamPropertyPhysicalFormat)) ||
            (o==device && a->mSelector==kAudioDevicePropertyNominalSampleRate);
    return 0;
}
OSStatus dataSize(AudioServerPlugInDriverRef,AudioObjectID o,pid_t,const AudioObjectPropertyAddress *a,UInt32 q,const void *v,UInt32 *s){return property(o,a,q,v,0,s,nullptr);}
OSStatus data(AudioServerPlugInDriverRef,AudioObjectID o,pid_t,const AudioObjectPropertyAddress *a,UInt32 q,const void *v,UInt32 n,UInt32 *s,void *out){if(!out)return kAudioHardwareIllegalOperationError;return property(o,a,q,v,n,s,out);}
OSStatus set(AudioServerPlugInDriverRef,AudioObjectID o,pid_t,const AudioObjectPropertyAddress *a,UInt32,const void *,UInt32 n,const void *v) {
    if(!a || !v)return kAudioHardwareIllegalOperationError;
    Boolean writable=false;OSStatus status=settable(driver,o,0,a,&writable);if(status)return status;
    if(!writable)return kAudioHardwareUnsupportedOperationError;
    if(o==volume) {
        if(n!=sizeof(Float32))return kAudioHardwareBadPropertySizeError;
        float value=*static_cast<const Float32 *>(v);if(!std::isfinite(value))return kAudioHardwareIllegalOperationError;
        if(a->mSelector==kAudioLevelControlPropertyDecibelValue)value=(value+60)/60;
        level.store(std::clamp(value,0.f,1.f));
        changed(volume,kAudioLevelControlPropertyScalarValue);changed(volume,kAudioLevelControlPropertyDecibelValue);return 0;
    }
    if(o==mute || (o==stream && a->mSelector==kAudioStreamPropertyIsActive)) {
        if(n!=sizeof(UInt32))return kAudioHardwareBadPropertySizeError;
        bool value=*static_cast<const UInt32 *>(v)!=0;
        if(o==mute)muted.store(value);else streamActive.store(value);changed(o,a->mSelector);return 0;
    }
    if(o==device) {
        if(n!=sizeof(Float64))return kAudioHardwareBadPropertySizeError;
        return *static_cast<const Float64 *>(v)==rate?0:kAudioDeviceUnsupportedFormatError;
    }
    if(n!=sizeof(AudioStreamBasicDescription))return kAudioHardwareBadPropertySizeError;
    auto f=format();return std::memcmp(v,&f,sizeof(f))==0?0:kAudioDeviceUnsupportedFormatError;
}
OSStatus start(AudioServerPlugInDriverRef,AudioObjectID d,UInt32) {
    if(d!=device)return kAudioHardwareBadObjectError;
    // AudioServerPlugIn.h explicitly permits StartIO to wait for hardware.
    // DoIOOperation remains bounded, lock-free and nonblocking.
    std::lock_guard<std::mutex> guard(lifecycle);
    auto *ring=audio.load();if(!nfa::bridgeAlive(ring,mach_continuous_time(),ticks))return kAudioHardwareNotRunningError;
    if(clients.load()==0) {
        ring->ioRunning.store(1);
        auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(6);
        while(ring->streamState.load()!=1) {
            if(!nfa::bridgeAlive(ring,mach_continuous_time(),ticks) || std::chrono::steady_clock::now()>=deadline) {
                ring->ioRunning.store(0);return kAudioHardwareNotRunningError;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        anchor.store(mach_absolute_time());seed.fetch_add(1);
    }
    clients.fetch_add(1);
    return 0;
}
OSStatus stop(AudioServerPlugInDriverRef,AudioObjectID d,UInt32) {
    if(d!=device)return kAudioHardwareBadObjectError;
    std::lock_guard<std::mutex> guard(lifecycle);
    uint32_t n=clients.load();while(n && !clients.compare_exchange_weak(n,n-1)){}
    if(n==1)if(auto *ring=audio.load())ring->ioRunning.store(0);return 0;
}
OSStatus timestamp(AudioServerPlugInDriverRef,AudioObjectID d,UInt32,Float64 *sample,UInt64 *time,UInt64 *s) {
    if(d!=device)return kAudioHardwareBadObjectError;
    if(!sample || !time || !s)return kAudioHardwareIllegalOperationError;
    uint64_t base=anchor.load(),now=mach_absolute_time();if(!base)base=now;
    uint64_t periods=uint64_t(double(now-base)*rate/ticks/512);
    *sample=double(periods*512);*time=base+uint64_t(*sample*ticks/rate);*s=seed.load();return 0;
}
OSStatus will(AudioServerPlugInDriverRef,AudioObjectID d,UInt32,UInt32 op,Boolean *doIt,Boolean *inPlace) {
    if(d!=device)return kAudioHardwareBadObjectError;
    if(!doIt || !inPlace)return kAudioHardwareIllegalOperationError;
    *doIt=op==kAudioServerPlugInIOOperationWriteMix;*inPlace=true;return 0;
}
OSStatus boundary(AudioServerPlugInDriverRef,AudioObjectID d,UInt32,UInt32,UInt32,const AudioServerPlugInIOCycleInfo *){return d==device?0:kAudioHardwareBadObjectError;}
OSStatus io(AudioServerPlugInDriverRef,AudioObjectID d,AudioObjectID st,UInt32,UInt32 op,UInt32 frames,const AudioServerPlugInIOCycleInfo *,void *buffer,void *) {
    if(d!=device || st!=stream)return kAudioHardwareBadObjectError;
    if(op!=kAudioServerPlugInIOOperationWriteMix)return 0;
    if(!buffer)return kAudioHardwareIllegalOperationError;
    auto *ring=audio.load(std::memory_order_acquire);
    if(ring && ring->ready.load(std::memory_order_acquire) && streamActive.load()) {
        float gain=muted.load()?0.f:std::pow(10.f,(level.load()*60-60)/20);
        nfa::pushAudio(*ring,static_cast<const float *>(buffer),frames,gain);
    }
    return 0;
}
AudioServerPlugInDriverInterface makeTable() {
    return {nullptr,query,retain,release,initialize,create,destroy,client,client,configure,configure,
            has,settable,dataSize,data,set,start,stop,timestamp,will,boundary,io,boundary};
}
struct Tables {Tables(){table=makeTable();}} tables;
}
extern "C" __attribute__((visibility("default"))) void *NFA_AUDIO_FACTORY(CFAllocatorRef,CFUUIDRef type) {
    if(!type || !CFEqual(type,kAudioServerPlugInTypeUUID))return nullptr;
    refs.fetch_add(1);return driver;
}
