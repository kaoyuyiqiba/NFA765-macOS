#include <cassert>
#include <cstdint>
#include <cstdio>
struct OSObject {};
struct IOInterruptEventSource {};
static bool held;
static unsigned long thread_id=1;
static unsigned calls;
struct IOFilterInterruptEventSource : IOInterruptEventSource {
 unsigned signals=0;
 void signalInterrupt(){assert(held);++signals;}
};
struct qwzmac_intr {
 IOFilterInterruptEventSource *src=nullptr;
 int (*fn)(void *)=nullptr;void *arg=nullptr;int index=0;char name[24]{};
 uint64_t count=0;bool dying=false;
};
#define QWZMAC_MAX_INTR 4
#define QLOG(...) ((void)0)
static qwzmac_intr gIntr[4];
static qwzmac_intr *gActiveIntr;
static unsigned long gActiveIntrThread;
static bool gIntrRepoll;
static int qwzmac_spl_held(){return held;}
static unsigned long qwzmac_thread_self(){return thread_id;}
static void qwzmac_spl_lock(){assert(!held);held=true;}
static void qwzmac_spl_unlock(){assert(held);held=false;}
#include "../build/test/irq_poll_impl.cpp"
static int handler(void *arg)
{
 assert(held);++calls;
 for(unsigned i=0;i<10;++i)assert(qwzmac_pci_intr_reschedule()==1);
 ++thread_id;assert(qwzmac_pci_intr_reschedule()==0);--thread_id;
 if(arg)gActiveIntr->dying=true;
 return 1;
}
int main()
{
 assert(qwzmac_pci_intr_reschedule()==0);
 IOFilterInterruptEventSource src,unknown;
 gIntr[0].src=&src;gIntr[0].fn=handler;
 qwzmac_intr_action(nullptr,&src,300);
 assert(calls==1 && src.signals==1 && !held && !gActiveIntr && !gIntrRepoll);
 assert(qwzmac_pci_intr_reschedule()==0);
 qwzmac_intr_action(nullptr,&src,1);
 assert(calls==2 && src.signals==2 && !held);
 gIntr[0].dying=true;qwzmac_intr_action(nullptr,&src,100);
 assert(calls==2 && src.signals==2 && !held && !gActiveIntr);
 gIntr[0].dying=false;gIntr[0].arg=&src;
 qwzmac_intr_action(nullptr,&src,1);assert(calls==3 && src.signals==2 && !held);
 qwzmac_intr_action(nullptr,&unknown,1);assert(calls==3 && !held);
 std::puts("IRQ coalesced software repoll/lifetime/thread tests: OK");
}
