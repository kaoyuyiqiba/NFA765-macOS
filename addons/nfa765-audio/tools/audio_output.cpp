#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <cstring>
#include <vector>
static AudioObjectPropertyAddress address(AudioObjectPropertySelector selector) {
    return {selector,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
}
static bool string(AudioDeviceID device,AudioObjectPropertySelector selector,char *text,size_t capacity) {
    auto a=address(selector);CFStringRef value=nullptr;UInt32 size=sizeof(value);
    if(AudioObjectGetPropertyData(device,&a,0,nullptr,&size,&value) || !value)return false;
    bool ok=CFStringGetCString(value,text,capacity,kCFStringEncodingUTF8);CFRelease(value);return ok;
}
int main(int argc,char **argv) {
    auto a=address(kAudioHardwarePropertyDevices);UInt32 size=0;
    if(AudioObjectGetPropertyDataSize(kAudioObjectSystemObject,&a,0,nullptr,&size))return 1;
    std::vector<AudioDeviceID> devices(size/sizeof(AudioDeviceID));
    if(AudioObjectGetPropertyData(kAudioObjectSystemObject,&a,0,nullptr,&size,devices.data()))return 1;
    AudioDeviceID current=0;UInt32 bytes=sizeof(current);auto def=address(kAudioHardwarePropertyDefaultOutputDevice);
    AudioObjectGetPropertyData(kAudioObjectSystemObject,&def,0,nullptr,&bytes,&current);
    for(auto id:devices) {
        char name[512]{},uid[512]{};string(id,kAudioObjectPropertyName,name,sizeof(name));string(id,kAudioDevicePropertyDeviceUID,uid,sizeof(uid));
        UInt32 alive=0;bytes=sizeof(alive);auto live=address(kAudioDevicePropertyDeviceIsAlive);
        AudioObjectGetPropertyData(id,&live,0,nullptr,&bytes,&alive);
        printf("id=%u default=%d alive=%u uid=%s name=%s\n",id,id==current,alive,uid,name);
        if(argc==3 && !strcmp(argv[1],"--select") && !strcmp(argv[2],uid)) {
            if(!alive)return 3;
            OSStatus status=AudioObjectSetPropertyData(kAudioObjectSystemObject,&def,0,nullptr,sizeof(id),&id);
            printf("Select status=%d\n",int(status));return status?1:0;
        }
    }
    return argc==1?0:2;
}
