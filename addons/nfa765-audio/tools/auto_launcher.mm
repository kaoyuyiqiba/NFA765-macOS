#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>
#include <signal.h>
#include <unistd.h>

// Stable application identity for normal macOS Bluetooth/Accessibility consent.
// All Bluetooth and audio work stays in the unprivileged child process.
static NSTask *worker;
static dispatch_source_t termination;
int main() {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        NSDictionary *options=@{(__bridge NSString *)kAXTrustedCheckOptionPrompt:@YES};
        if(!AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options))
            NSLog(@"Automatic aptX needs Accessibility permission to operate native Bluetooth settings.");
        NSString *root=@"/Library/Application Support/NFA765 aptX/runtime";
        worker=[NSTask new];
        worker.executableURL=[NSURL fileURLWithPath:@"/usr/bin/python3"];
        worker.arguments=@[[root stringByAppendingPathComponent:@"scripts/start-aptx.py"],@"--auto",@"--quiet"];
        worker.terminationHandler=^(NSTask *task){exit(task.terminationStatus);};
        signal(SIGTERM,SIG_IGN);signal(SIGINT,SIG_IGN);
        termination=dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL,SIGTERM,0,dispatch_get_main_queue());
        dispatch_source_set_event_handler(termination,^{if(worker.running)kill(worker.processIdentifier,SIGTERM);else exit(0);});
        dispatch_resume(termination);
        NSError *error=nil;
        if(![worker launchAndReturnError:&error]){NSLog(@"aptX launcher failed: %@",error);return 1;}
        [NSApp run];
    }
    return 0;
}
