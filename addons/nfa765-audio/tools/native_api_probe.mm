#import <Foundation/Foundation.h>
#import <IOBluetooth/IOBluetooth.h>
#include <CoreAudio/CoreAudio.h>
#include <cstdio>

static void probe() {
    @autoreleasepool {
        AudioDeviceID output = kAudioObjectUnknown;
        UInt32 bytes = sizeof(output);
        AudioObjectPropertyAddress property = {kAudioHardwarePropertyDefaultOutputDevice,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
        OSStatus status = AudioObjectGetPropertyData(kAudioObjectSystemObject,&property,0,nullptr,&bytes,&output);
        UInt32 running = 0;
        if (!status) {
            bytes = sizeof(running);
            property.mSelector = kAudioDevicePropertyDeviceIsRunningSomewhere;
            status = AudioObjectGetPropertyData(output,&property,0,nullptr,&bytes,&running);
        }
        std::printf("Default output running query: status=%d running=%u\n",int(status),unsigned(running));
        NSArray *devices = [IOBluetoothDevice pairedDevices];
        for (IOBluetoothDevice *device in devices) {
            std::printf("Paired: %s %s connected=%d\n",[[device addressString] UTF8String],[[device name] UTF8String],int([device isConnected]));
            if ([device isConnected]) {
                for (IOBluetoothSDPServiceRecord *service in [device services]) {
                    BluetoothL2CAPPSM psm = 0;
                    IOReturn result = [service getL2CAPPSM:&psm];
                    std::printf("  service=%s psm=%04x status=%08x\n",[[service getServiceName] UTF8String],unsigned(psm),unsigned(result));
                }
            }
        }
    }
}
int main() {
    setvbuf(stdout,nullptr,_IOLBF,0);
    // The Sequoia IOBluetooth shim's initialization synchronously waits for
    // callbacks on the main queue. Keep that queue available while querying.
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{ probe(); exit(0); });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC),dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        std::fprintf(stderr,"Native Bluetooth API query timed out after 10 seconds\n"); _Exit(124);
    });
    dispatch_main();
}
