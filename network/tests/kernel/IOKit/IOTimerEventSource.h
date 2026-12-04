#pragma once
#include <IOKit/IOWorkLoop.h>
#include <kern/thread_call.h>
#include <stdint.h>
class IOTimerEventSource : public OSObject {
public:
 using Action=void (*)(OSObject *,IOTimerEventSource *);
 OSObject *owner;
 Action action;
 IOWorkLoop *loop=nullptr;
 thread_call_t tc;
 uint64_t generation=0, scheduled=0;
 bool enabled=true;
 static IOTimerEventSource *timerEventSource(OSObject *,Action);
 IOReturn wakeAtTime(uint64_t);
 void cancelTimeout();
 ~IOTimerEventSource();
};
