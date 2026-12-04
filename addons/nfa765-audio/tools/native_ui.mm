#import <Cocoa/Cocoa.h>
#include <cstdio>
#include <cstdlib>
int main(int argc,char **argv) {
    @autoreleasepool {
        if(argc==2 && !strcmp(argv[1],"--trusted"))return AXIsProcessTrusted()?0:1;
        if(argc==2 && !strcmp(argv[1],"--front")) {
            puts(NSWorkspace.sharedWorkspace.frontmostApplication.bundleURL.path.UTF8String?:"");return 0;
        }
        if(argc==3 && !strcmp(argv[1],"--restore")) {
            if([NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier isEqualToString:@"com.apple.systempreferences"]) {
                NSURL *url=[NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[2]]];
                NSWorkspaceOpenConfiguration *configuration=[NSWorkspaceOpenConfiguration configuration];
                configuration.activates=YES;
                auto done=dispatch_semaphore_create(0);
                [NSWorkspace.sharedWorkspace openApplicationAtURL:url configuration:configuration completionHandler:^(NSRunningApplication *,NSError *){dispatch_semaphore_signal(done);}];
                dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC));
            }
            return 0;
        }
        if(argc==4 && !strcmp(argv[1],"--hover")) {
            CGEventRef event=CGEventCreateMouseEvent(nullptr,kCGEventMouseMoved,CGPointMake(atof(argv[2]),atof(argv[3])),kCGMouseButtonLeft);
            if(!event)return 1;
            CGEventPost(kCGHIDEventTap,event);CFRelease(event);return 0;
        }
    }
    return 2;
}
