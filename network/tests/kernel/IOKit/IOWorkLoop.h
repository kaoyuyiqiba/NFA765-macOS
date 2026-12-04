#pragma once
#include <pthread.h>
class OSObject {
 unsigned refs=1;
public:
 virtual ~OSObject() = default;
 void retain() { __atomic_add_fetch(&refs,1,__ATOMIC_SEQ_CST); }
 void release() { if (!__atomic_sub_fetch(&refs,1,__ATOMIC_SEQ_CST)) delete this; }
};
using IOReturn=int;
constexpr int kIOReturnSuccess=0;
class IOTimerEventSource;
class IOWorkLoop : public OSObject {
public:
 pthread_mutex_t gate;
 IOWorkLoop();
 ~IOWorkLoop();
 static IOWorkLoop *workLoop();
 IOReturn addEventSource(IOTimerEventSource *);
 IOReturn removeEventSource(IOTimerEventSource *);
 using Action=IOReturn (*)(OSObject *,void *,void *,void *,void *);
 IOReturn runAction(Action,OSObject *,void * = nullptr,void * = nullptr,void * = nullptr,void * = nullptr);
};
