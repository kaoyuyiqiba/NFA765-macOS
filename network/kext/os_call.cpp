/* Public IOKit callouts; no private Mach KPI dependency.
 * SPDX-License-Identifier: GPL-2.0-only */
#include <IOKit/IOLib.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <libkern/c++/OSData.h>
#include <kern/clock.h>
#include "os_bridge.h"

struct qwzmac_call {
 IOWorkLoop *loop;
 IOTimerEventSource *timer;
 OSData *owner;
 thread_call_func_t fn;
 void *arg;
 bool pending;
};

static void invoke(OSObject *owner, IOTimerEventSource *)
{
 auto c = *static_cast<qwzmac_call *const *>(static_cast<OSData *>(owner)->getBytesNoCopy());
 __atomic_store_n(&c->pending, false, __ATOMIC_SEQ_CST);
 c->fn(c->arg, nullptr);
 // The IOKit gate remains closed until this entire action has returned.
}

qwzmac_call_t qwzmac_call_allocate(thread_call_func_t fn, void *arg)
{
 auto c = static_cast<qwzmac_call *>(IOMalloc(sizeof(qwzmac_call)));
 if (!c) return nullptr;
 c->fn=fn; c->arg=arg; c->pending=false;
 c->loop=IOWorkLoop::workLoop();
 c->owner=OSData::withBytes(&c, sizeof(c));
 c->timer=c->owner ? IOTimerEventSource::timerEventSource(c->owner, invoke) : nullptr;
 if (!c->loop || !c->timer || c->loop->addEventSource(c->timer)!=kIOReturnSuccess) {
  if (c->timer) c->timer->release();
  if (c->owner) c->owner->release();
  if (c->loop) c->loop->release();
  IOFree(c,sizeof(*c)); return nullptr;
 }
 return c;
}
bool qwzmac_call_enter_delayed(qwzmac_call_t c, uint64_t deadline)
{
 bool was=__atomic_exchange_n(&c->pending,true,__ATOMIC_SEQ_CST);
 c->timer->wakeAtTime(deadline ? deadline : 1);
 return was;
}
bool qwzmac_call_enter(qwzmac_call_t c)
{
 uint64_t now; clock_get_uptime(&now);
 return qwzmac_call_enter_delayed(c,now);
}
bool qwzmac_call_cancel(qwzmac_call_t c)
{
 bool was=__atomic_exchange_n(&c->pending,false,__ATOMIC_SEQ_CST);
 // Default (passive) IOTimerEventSource cancellation does not wait for an
 // action. It can therefore be used while the protocol spl lock is held.
 c->timer->cancelTimeout();
 return was;
}
static IOReturn drain(OSObject *, void *arg, void *, void *, void *)
{
 auto c=static_cast<qwzmac_call *>(arg);
 qwzmac_call_cancel(c);
 return kIOReturnSuccess;
}
bool qwzmac_call_cancel_wait(qwzmac_call_t c)
{
 // Caller prevents rearming and must drop spl/other locks needed by its
 // callback. A dispatched IOKit timeout either finishes before this gate is
 // acquired, or observes the cancelled generation and skips our action.
 bool was=__atomic_load_n(&c->pending,__ATOMIC_SEQ_CST);
 c->loop->runAction(drain,c->owner,c);
 return was;
}
bool qwzmac_call_free(qwzmac_call_t c)
{
 qwzmac_call_cancel_wait(c);
 c->loop->removeEventSource(c->timer);
 c->timer->release(); c->owner->release(); c->loop->release();
 IOFree(c,sizeof(*c));
 return true;
}
