#import <Foundation/Foundation.h>
#import <IOBluetooth/IOBluetooth.h>
#include <cstdio>
// Public IOBluetooth API: bounded paging of this one already-paired headset.
// An offline headset causes no UI and no new pairing request.
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    NSString *address=[NSString stringWithUTF8String:argv[1]];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        @autoreleasepool {
            IOBluetoothDevice *device=[IOBluetoothDevice deviceWithAddressString:address];
            if(!device || !device.isPaired)exit(2);
            if(device.isConnected)exit(0);
            IOReturn result=[device openConnection:nil withPageTimeout:0x1000 authenticationRequired:YES];
            printf("Paired headset connection status=0x%08x\n",unsigned(result));
            exit(device.isConnected?0:1);
        }
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,8*NSEC_PER_SEC),dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{_Exit(124);});
    dispatch_main();
}
