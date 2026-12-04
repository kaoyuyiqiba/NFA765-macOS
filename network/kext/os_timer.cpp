/* QwzWifi: native timer backing. SPDX-License-Identifier: GPL-2.0-only */
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <kern/thread_call.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include "../compat/include/qwzmac/os.h"
#include "os_bridge.h"
#define QLOG(fmt, ...) qwzmac_log("QwzWifi: " fmt "\n", ##__VA_ARGS__)

struct qwzmac_timer;
static IOLock *gTimerLock;
static qwzmac_timer *gTimers;
static qwzmac_call_t gReaper;
static void qwzmac_timer_reap(thread_call_param_t, thread_call_param_t);
static volatile int gTimersDead, gTimersRunning;

bool qwzmac_timers_init(void)
{
	gTimerLock = IOLockAlloc();
	gTimers = nullptr;
	gTimersDead = gTimersRunning = 0;
    if (!gTimerLock) return false;
    gReaper = qwzmac_call_allocate(qwzmac_timer_reap, nullptr);
    if (!gReaper) { IOLockFree(gTimerLock); gTimerLock=nullptr; return false; }
    return true;
}

/* Timers. */

/*
 * IOKit workloop gates drain the action through its full return.
 * IOKit generation checks suppress callbacks dispatched before cancellation.
 * Ordinary timeout callbacks and owner cleanup share spl; drains pin the
 * timer, suppress rearming and drop the full recursive lock nesting.
 *
 * The list owns lazy backing by timeout address; node cleanup releases it.
 * qwzmac_timers_quiesce() stops remaining softc timers before teardown,
 * os_fini frees them.
 */
struct qwzmac_timer {
	qwzmac_call_t	tc;
	void		(*fn)(void *);
	void		*arg;
	thread_t	runner;		/* protected by spl */
	bool		retired;
	unsigned	draining;
	unsigned	waiters;	/* pins backing while spl is dropped */
	qwzmac_timer	*next, **prevp;
};


static void qwzmac_timer_release(qwzmac_timer *);

static void
qwzmac_timer_main(thread_call_param_t p0, thread_call_param_t p1)
{
	qwzmac_timer *t = (qwzmac_timer *)p0;

	(void)p1;
	__atomic_add_fetch(&gTimersRunning, 1, __ATOMIC_SEQ_CST);
	qwzmac_spl_lock();
	t->runner = current_thread();
	if (!t->retired && !__atomic_load_n(&gTimersDead, __ATOMIC_SEQ_CST))
		t->fn(t->arg);
	t->runner = THREAD_NULL;
    // Keep self-retired calls registered until a different callback drains
    // their full return into XNU. This closes the module-unload epilogue race.
    if (t->retired && t->waiters == 0 && !gTimersDead)
        qwzmac_call_enter_delayed(gReaper, 0);
	qwzmac_spl_unlock();
	__atomic_sub_fetch(&gTimersRunning, 1, __ATOMIC_SEQ_CST);
}

void
qwzmac_timers_quiesce(void)
{
    qwzmac_spl_lock();
    __atomic_store_n(&gTimersDead, 1, __ATOMIC_SEQ_CST);
    unsigned depth = qwzmac_spl_drop_all();
    qwzmac_call_cancel_wait(gReaper);
    qwzmac_call_cancel_wait(gReaper);
    qwzmac_spl_restore(depth);
    // Pin the full list, including callbacks dispatched but not yet in our wrapper.
    for (qwzmac_timer *t = gTimers; t; t = t->next) ++t->waiters;
    for (qwzmac_timer *t = gTimers; t; t = t->next) qwzmac_timer_cancel_wait(t);
    for (qwzmac_timer *t = gTimers, *next; t; t = next) {
        next = t->next;
        if (--t->waiters == 0 && t->retired) qwzmac_timer_release(t);
    }
    qwzmac_spl_unlock();
}

void
qwzmac_timers_fini(void)
{
	qwzmac_timers_quiesce();
	if (gTimerLock == nullptr)
		return;
	for (;;) {
		IOLockLock(gTimerLock);
		qwzmac_timer *t = gTimers;
		IOLockUnlock(gTimerLock);
		if (t == nullptr)
			break;
		qwzmac_timer_free(t);
	}
	qwzmac_call_free(gReaper); gReaper=nullptr;
	IOLockFree(gTimerLock);
	gTimerLock = nullptr;
}

void *
qwzmac_timer_alloc(void (*fn)(void *), void *arg)
{
	qwzmac_timer *t;

	t = (qwzmac_timer *)IOMalloc(sizeof(*t));
	if (t == nullptr)
		return nullptr;
	t->fn = fn;
	t->arg = arg;
	t->runner = THREAD_NULL;
	t->retired = false;
	t->waiters = 0;
	t->draining = 0;
	t->tc = qwzmac_call_allocate(qwzmac_timer_main, t);
	if (t->tc == nullptr) {
		IOFree(t, sizeof(*t));
		return nullptr;
	}
	IOLockLock(gTimerLock);
	t->next = gTimers;
	if (gTimers != nullptr)
		gTimers->prevp = &t->next;
	t->prevp = &gTimers;
	gTimers = t;
	IOLockUnlock(gTimerLock);
	return t;
}

void *
qwzmac_timer_lookup(void (*fn)(void *), void *arg)
{
	qwzmac_timer *t;

	IOLockLock(gTimerLock);
	for (t = gTimers; t != nullptr; t = t->next) {
		if (!t->retired && t->fn == fn && t->arg == arg)
			break;
	}
	IOLockUnlock(gTimerLock);
	return t;
}

/* Called under spl, after the body and all external waiters are finished. */
static void
qwzmac_timer_release(qwzmac_timer *t)
{
	if (!qwzmac_call_free(t->tc)) {
		QLOG("timer still pending at free; keeping it registered");
		return;
	}
	IOLockLock(gTimerLock);
	*t->prevp = t->next;
	if (t->next != nullptr)
		t->next->prevp = t->prevp;
	IOLockUnlock(gTimerLock);
	IOFree(t, sizeof(*t));
}

void
qwzmac_timer_free(void *p)
{
	qwzmac_timer *t = (qwzmac_timer *)p;

	if (t == nullptr)
		return;
	qwzmac_spl_lock();
	t->retired = true;
	qwzmac_call_cancel(t->tc);
	if (t->runner != current_thread()) {
		t->waiters++; /* keep backing alive through cancel_wait */
		qwzmac_timer_cancel_wait(t);
		if (--t->waiters == 0)
			qwzmac_timer_release(t);
	}
	/* Self-destruction is completed by the wrapper or its last waiter. */
	qwzmac_spl_unlock();
}

int
qwzmac_timer_enter(void *p, uint64_t nsecs)
{
	qwzmac_timer *t = (qwzmac_timer *)p;
	uint64_t abs, deadline;

	if (t->retired || t->draining || __atomic_load_n(&gTimersDead, __ATOMIC_SEQ_CST))
		return 0;
	nanoseconds_to_absolutetime(nsecs, &abs);
	clock_get_uptime(&deadline);
	deadline += abs;
	return qwzmac_call_enter_delayed(t->tc, deadline) ? 1 : 0;
}

int
qwzmac_timer_cancel(void *p)
{
	qwzmac_timer *t = (qwzmac_timer *)p;

	return qwzmac_call_cancel(t->tc) ? 1 : 0;
}

int
qwzmac_timer_cancel_wait(void *p)
{
	qwzmac_timer *t = (qwzmac_timer *)p;

	int cancelled;

	qwzmac_spl_lock();
	t->waiters++;
	cancelled = qwzmac_call_cancel(t->tc) ? 1 : 0;
	if (t->runner != current_thread()) {
        ++t->draining;
        unsigned depth = qwzmac_spl_drop_all();
        cancelled |= qwzmac_call_cancel_wait(t->tc) ? 1 : 0;
        // A callback already running before draining may have queued a follow-up.
        qwzmac_call_cancel_wait(t->tc);
        qwzmac_spl_restore(depth);
        --t->draining;
	}
	if (--t->waiters == 0 && t->retired && t->runner == THREAD_NULL)
		qwzmac_timer_release(t);
	qwzmac_spl_unlock();
	return cancelled;
}

static void qwzmac_timer_reap(thread_call_param_t, thread_call_param_t)
{
 qwzmac_spl_lock();
 for (;;) {
  qwzmac_timer *t;
  for (t=gTimers;t;t=t->next) if (t->retired && !t->waiters) break;
  if (!t) break;
  ++t->waiters;
  qwzmac_timer_cancel_wait(t);
  if (--t->waiters == 0) qwzmac_timer_release(t);
 }
 qwzmac_spl_unlock();
}
