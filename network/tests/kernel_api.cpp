/* Host substitutes for system APIs only. No qwzmac_timer_* implementation.
 * The production os_timer.cpp and os_lock.cpp are linked into the tests.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <kern/thread_call.h>
#include <kern/thread.h>
#include <kern/clock.h>
#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "../kext/os_bridge.h"

extern "C" {
static unsigned allocations, live_calls, live_backings;
static int pause_entry, waiting;
unsigned test_timer_allocations() { return __atomic_load_n(&allocations, __ATOMIC_SEQ_CST); }
unsigned test_timer_live() { return __atomic_load_n(&live_calls, __ATOMIC_SEQ_CST); }
unsigned test_iokit_live() { return __atomic_load_n(&live_backings, __ATOMIC_SEQ_CST); }
void test_timer_pause_entry(int value) { __atomic_store_n(&pause_entry, value, __ATOMIC_SEQ_CST); }
void test_timer_reset_waiting() { __atomic_store_n(&waiting, 0, __ATOMIC_SEQ_CST); }
int test_timer_waiting() { return __atomic_load_n(&waiting, __ATOMIC_SEQ_CST); }
static int dispatched;
int test_timer_active() { return __atomic_load_n(&dispatched, __ATOMIC_SEQ_CST); }
void test_kernel_start()
{
	alarm(20); /* fail instead of hanging forever on a timer regression */
	assert(qwzmac_spl_init());
	assert(qwzmac_timers_init());
}
void test_kernel_stop()
{
	qwzmac_timers_fini();
	qwzmac_spl_fini();
}
}

static uint64_t now_ns()
{
	timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return uint64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
}
static timespec realtime_after(uint64_t ns)
{
	timespec ts;
	clock_gettime(CLOCK_REALTIME, &ts);
	uint64_t end = uint64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec + ns;
	return { time_t(end / 1000000000), long(end % 1000000000) };
}
void clock_get_uptime(uint64_t *p) { *p = now_ns(); }
void nanoseconds_to_absolutetime(uint64_t ns, uint64_t *p) { *p = ns; }
thread_t current_thread() { return pthread_self(); }
void IOSleep(unsigned ms) { usleep(ms * 1000); }
void OSReportWithBacktrace(const char *, ...) { abort(); }
void *IOMalloc(size_t n)
{
	void *p = malloc(n);
	if (p) __atomic_add_fetch(&live_backings, 1, __ATOMIC_SEQ_CST);
	return p;
}
void IOFree(void *p, size_t)
{
	__atomic_sub_fetch(&live_backings, 1, __ATOMIC_SEQ_CST);
	free(p);
}

struct IOLock { pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; };
IOLock *IOLockAlloc() { return new IOLock; }
void IOLockFree(IOLock *l) { pthread_mutex_destroy(&l->m); delete l; }
void IOLockLock(IOLock *l) { pthread_mutex_lock(&l->m); }
void IOLockUnlock(IOLock *l) { pthread_mutex_unlock(&l->m); }

struct waiter { void *event; bool woken; waiter *next; };
struct IORecursiveLock {
	pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
	pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
	waiter *waiters = nullptr;
};
static thread_local IORecursiveLock *held;
static thread_local unsigned depth;
IORecursiveLock *IORecursiveLockAlloc() { return new IORecursiveLock; }
void IORecursiveLockFree(IORecursiveLock *l)
{
	assert(!l->waiters && held != l);
	pthread_cond_destroy(&l->cv);
	pthread_mutex_destroy(&l->m);
	delete l;
}
void IORecursiveLockLock(IORecursiveLock *l)
{
	if (held == l) { depth++; return; }
	assert(!held);
	pthread_mutex_lock(&l->m);
	held = l; depth = 1;
}
void IORecursiveLockUnlock(IORecursiveLock *l)
{
	assert(held == l && depth);
	if (--depth) return;
	held = nullptr;
	pthread_mutex_unlock(&l->m);
}
bool IORecursiveLockHaveLock(IORecursiveLock *l) { return held == l; }
int IORecursiveLockSleepDeadline(IORecursiveLock *l, void *event,
    uint64_t deadline, uint32_t)
{
	assert(held == l);
	waiter w = { event, false, l->waiters };
	l->waiters = &w;
	unsigned saved = depth;
	held = nullptr; depth = 0;
	int e = 0;
	while (!w.woken && e != ETIMEDOUT) {
		if (deadline) {
			uint64_t now = now_ns();
			if (now >= deadline) { e = ETIMEDOUT; break; }
			timespec ts = realtime_after(deadline - now);
			e = pthread_cond_timedwait(&l->cv, &l->m, &ts);
		} else e = pthread_cond_wait(&l->cv, &l->m);
	}
	for (waiter **pp = &l->waiters; *pp; pp = &(*pp)->next)
		if (*pp == &w) { *pp = w.next; break; }
	held = l; depth = saved;
	return e == ETIMEDOUT ? THREAD_TIMED_OUT : 0;
}
int IORecursiveLockSleep(IORecursiveLock *l, void *e, uint32_t type)
{ return IORecursiveLockSleepDeadline(l, e, 0, type); }
void IORecursiveLockWakeup(IORecursiveLock *l, void *event, bool one)
{
	assert(held == l);
	for (waiter *w = l->waiters; w; w = w->next)
		if (w->event == event && !w->woken) {
			w->woken = true;
			if (one) break;
		}
	pthread_cond_broadcast(&l->cv);
}

/* Passive IOTimerEventSource model: cancellation changes generation without
 * waiting. System callouts retain the source and workloop, take the gate,
 * then validate generation before invoking driver code. */
#include <IOKit/IOTimerEventSource.h>
struct thread_call {
 IOTimerEventSource *source;
 pthread_t worker;
 pthread_mutex_t m=PTHREAD_MUTEX_INITIALIZER;
 pthread_cond_t cv=PTHREAD_COND_INITIALIZER;
 uint64_t deadline=0,generation=0;
 bool pending=false,running=false,stop=false;
};
static void *work(void *p)
{
 auto t=static_cast<thread_call *>(p);
 pthread_mutex_lock(&t->m);
 while (!t->stop) {
  if (!t->pending) { pthread_cond_wait(&t->cv,&t->m); continue; }
  if (now_ns()<t->deadline) {
   timespec ts=realtime_after(t->deadline-now_ns());
   pthread_cond_timedwait(&t->cv,&t->m,&ts); continue;
  }
  auto s=t->source; auto loop=s->loop; auto gen=t->generation;
  s->retain(); loop->retain();
  t->pending=false; t->running=true;
  __atomic_add_fetch(&dispatched,1,__ATOMIC_SEQ_CST);
  pthread_mutex_unlock(&t->m);
  while (__atomic_load_n(&pause_entry,__ATOMIC_SEQ_CST)) usleep(1000);
  pthread_mutex_lock(&loop->gate);
  if (__atomic_load_n(&s->generation,__ATOMIC_SEQ_CST)==gen && s->enabled)
   s->action(s->owner,s);
  pthread_mutex_unlock(&loop->gate);
  // The source may be the last reference. Release only after signalling
  // completion, just as IOKit returns into XNU rather than driver text.
  pthread_mutex_lock(&t->m);
  t->running=false;
  __atomic_sub_fetch(&dispatched,1,__ATOMIC_SEQ_CST);
  pthread_cond_broadcast(&t->cv);
  pthread_mutex_unlock(&t->m);
  loop->release(); s->release();
  pthread_mutex_lock(&t->m);
 }
 pthread_mutex_unlock(&t->m);
 return nullptr;
}
IOWorkLoop::IOWorkLoop()
{
 pthread_mutexattr_t attr; pthread_mutexattr_init(&attr);
 pthread_mutexattr_settype(&attr,PTHREAD_MUTEX_RECURSIVE);
 pthread_mutex_init(&gate,&attr); pthread_mutexattr_destroy(&attr);
}
IOWorkLoop::~IOWorkLoop() { pthread_mutex_destroy(&gate); }
IOWorkLoop *IOWorkLoop::workLoop() { return new IOWorkLoop; }
IOReturn IOWorkLoop::addEventSource(IOTimerEventSource *s)
{ s->loop=this; s->retain(); return 0; }
IOReturn IOWorkLoop::removeEventSource(IOTimerEventSource *s)
{
 pthread_mutex_lock(&gate); s->cancelTimeout(); s->loop=nullptr;
 pthread_mutex_unlock(&gate); s->release(); return 0;
}
IOReturn IOWorkLoop::runAction(Action a,OSObject *owner,void *p0,void *p1,void *p2,void *p3)
{
 if (pthread_mutex_trylock(&gate)) {
  __atomic_store_n(&waiting,1,__ATOMIC_SEQ_CST);
  pthread_mutex_lock(&gate);
 }
 auto ret=a(owner,p0,p1,p2,p3);
 pthread_mutex_unlock(&gate); return ret;
}
IOTimerEventSource *IOTimerEventSource::timerEventSource(OSObject *owner,Action action)
{
 auto s=new IOTimerEventSource; s->owner=owner; s->action=action;
 auto t=new thread_call; s->tc=t; t->source=s;
 __atomic_add_fetch(&allocations,1,__ATOMIC_SEQ_CST);
 __atomic_add_fetch(&live_calls,1,__ATOMIC_SEQ_CST);
 assert(!pthread_create(&t->worker,nullptr,work,t)); return s;
}
IOReturn IOTimerEventSource::wakeAtTime(uint64_t deadline)
{
 pthread_mutex_lock(&tc->m);
 tc->generation=__atomic_add_fetch(&generation,1,__ATOMIC_SEQ_CST);
 tc->pending=true; tc->deadline=deadline;
 pthread_cond_signal(&tc->cv); pthread_mutex_unlock(&tc->m); return 0;
}
void IOTimerEventSource::cancelTimeout()
{
 pthread_mutex_lock(&tc->m);
 __atomic_add_fetch(&generation,1,__ATOMIC_SEQ_CST);
 tc->pending=false;
 pthread_cond_signal(&tc->cv); pthread_mutex_unlock(&tc->m);
}
IOTimerEventSource::~IOTimerEventSource()
{
 auto t=tc;
 pthread_mutex_lock(&t->m); t->stop=true;
 pthread_cond_signal(&t->cv); pthread_mutex_unlock(&t->m);
 // System work retains us while dispatched. The test worker owns a fixed
 // source; release from it must defer destroying the kernel work item.
 if (pthread_equal(t->worker,pthread_self())) {
  // The worker still uses t after releasing s. Defer join and destruction.
  pthread_t cleaner;
  assert(!pthread_create(&cleaner,nullptr,[](void *p)->void * {
   auto t=static_cast<thread_call *>(p); pthread_join(t->worker,nullptr);
   pthread_cond_destroy(&t->cv); pthread_mutex_destroy(&t->m); delete t;
   __atomic_sub_fetch(&live_calls,1,__ATOMIC_SEQ_CST); return nullptr;
  },t));
  pthread_detach(cleaner);
 } else {
  pthread_join(t->worker,nullptr);
  pthread_cond_destroy(&t->cv); pthread_mutex_destroy(&t->m); delete t;
  __atomic_sub_fetch(&live_calls,1,__ATOMIC_SEQ_CST);
 }
}
