#import <Foundation/Foundation.h>
#import <IOBluetooth/IOBluetooth.h>
#include <cstdio>
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    NSString *address=[NSString stringWithUTF8String:argv[1]];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        @autoreleasepool {
            IOBluetoothDevice *device=[IOBluetoothDevice deviceWithAddressString:address];
            if(!device || ![device isPaired])exit(2);
            IOReturn status=[device closeConnection];
            printf("Disconnect status: 0x%08x\n",unsigned(status));
            exit(status?1:0);
        }
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC),dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{_Exit(124);});
    dispatch_main();
}
