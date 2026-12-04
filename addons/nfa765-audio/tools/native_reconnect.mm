#import <Foundation/Foundation.h>
#import <CoreBluetooth/CoreBluetooth.h>
#import <IOBluetooth/IOBluetooth.h>
#import <objc/runtime.h>
#include <cstdio>

// Private CoreBluetooth calls, confined to an explicit diagnostic helper.
// No daemon injection, entitlement forging, preference change, or USB ownership.
@interface NSObject (NfaNativeConnection)
- (id)classicPeer;
- (void)setPeerDevice:(id)device;
- (void)setConnectionFlags:(uint32_t)flags;
- (void)setServiceFlags:(uint32_t)flags;
- (void)setConnectTimeoutSeconds:(double)seconds;
- (void)activateWithCompletion:(void (^)(NSError *error))completion;
@end
static id connection;
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    setvbuf(stdout,nullptr,_IOLBF,0);
    NSString *address=[NSString stringWithUTF8String:argv[1]];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        @autoreleasepool {
            IOBluetoothDevice *device=[IOBluetoothDevice deviceWithAddressString:address];
            if(!device || ![device isPaired]){std::fprintf(stderr,"Device is not paired\n");exit(1);}
            id peer=[device classicPeer];
            id identifier=[peer valueForKey:@"identifier"];
            std::printf("Native peer class=%s identifier=%s\n",class_getName([peer class]),[[identifier description] UTF8String]);
            id nativeDevice=[NSClassFromString(@"CBDevice") new];
            [nativeDevice setValue:[identifier isKindOfClass:[NSUUID class]] ? [identifier UUIDString] : identifier forKey:@"identifier"];
            connection=[NSClassFromString(@"CBConnection") new];
            [connection setPeerDevice:nativeDevice];
            [connection setConnectionFlags:0x12];
            [connection setServiceFlags:0x00800019];
            [connection setConnectTimeoutSeconds:12];
            [connection activateWithCompletion:^(NSError *error){
                std::printf("Native profile reconnect: %s\n",error ? [[error description] UTF8String] : "success");exit(error?1:0);
            }];
        }
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,15*NSEC_PER_SEC),dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        std::fprintf(stderr,"Native reconnect timeout\n");_Exit(124);
    });
    dispatch_main();
}
