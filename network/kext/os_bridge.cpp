/*
 * QwzWifi: implementation of qwzmac/os.h on IOKit and Mach.
 * Hardware and miscellaneous services; locks and timers are in os_lock.cpp
 * and os_timer.cpp so host tests can compile those implementations directly.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOFilterInterruptEventSource.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <libkern/OSDebug.h>
#include <kern/thread_call.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <sys/random.h>
#include <sys/errno.h>

#include "../compat/include/qwzmac/os.h"
#include "os_bridge.h"

#define QLOG(fmt, ...) qwzmac_log("QwzWifi: " fmt "\n", ##__VA_ARGS__)

static IOService	*gOwner;
static IOPCIDevice	*gPci;
static IOWorkLoop	*gWorkLoop;
static IOMemoryMap	*gBarMap[6];

#define QWZMAC_MAX_INTR	4
struct qwzmac_intr {
	IOFilterInterruptEventSource *src;
	int	(*fn)(void *);
	void	*arg;
	int	index;
	char	name[24];
	uint64_t count;
	volatile bool dying;	/* disestablished, removal may be deferred */
};
static qwzmac_intr gIntr[QWZMAC_MAX_INTR];
/* Accessed under spl; valid only during the matching workloop action. */
static qwzmac_intr *gActiveIntr;
static unsigned long gActiveIntrThread;
static bool gIntrRepoll;

int qwzmac_pci_intr_reschedule(void)
{
 if (!qwzmac_spl_held() || !gActiveIntr || gActiveIntr->dying ||
     gActiveIntrThread != qwzmac_thread_self()) return 0;
 gIntrRepoll = true;
 return 1;
}

static void qwzmac_threads_fini();
/* Lifecycle (called from Nfa765Wifi::start/stop). */

bool
qwzmac_os_init(IOService *owner, IOPCIDevice *pci)
{
	if (!qwzmac_spl_init())
		return false;
	bool timersReady = qwzmac_timers_init();
	gWorkLoop = IOWorkLoop::workLoop();
	if (gWorkLoop == nullptr || !timersReady) {
		if (gWorkLoop != nullptr)
			gWorkLoop->release();
		gWorkLoop = nullptr;
		if (timersReady)
			qwzmac_timers_fini();
		qwzmac_spl_fini();
		return false;
	}
	gOwner = owner;
	gPci = pci;
	bzero(gIntr, sizeof(gIntr));
	bzero(gBarMap, sizeof(gBarMap));
	return true;
}

void
qwzmac_os_fini(void)
{
	qwzmac_threads_fini();
	qwzmac_timers_fini();
	/* Also removes sources whose removal had to be deferred. */
	for (int i = 0; i < QWZMAC_MAX_INTR; i++) {
		qwzmac_intr *ih = &gIntr[i];

		if (ih->src == nullptr)
			continue;
		ih->dying = true;
		ih->src->disable();
		gWorkLoop->removeEventSource(ih->src);
		ih->src->release();
		ih->src = nullptr;
	}
	for (int i = 0; i < 6; i++) {
		if (gBarMap[i] != nullptr) {
			gBarMap[i]->release();
			gBarMap[i] = nullptr;
		}
	}
	if (gWorkLoop != nullptr) {
		gWorkLoop->release();
		gWorkLoop = nullptr;
	}
	qwzmac_spl_fini();
	gOwner = nullptr;
	gPci = nullptr;
}

/* Logging: qwzmac_vlog/qwzmac_log live in qwzlog.cpp. */

void
qwzmac_backtrace(void)
{
	OSReportWithBacktrace("QwzWifi: backtrace");
}

/* Heap. IOMalloc may block; nothing here runs in primary interrupt context. */

void *
qwzmac_malloc(size_t size, int canwait)
{
	(void)canwait;
	return IOMalloc(size);
}

void
qwzmac_free(void *p, size_t size)
{
	IOFree(p, size);
}

/* Time. */

uint64_t
qwzmac_nsecuptime(void)
{
	uint64_t abs, ns;

	clock_get_uptime(&abs);
	absolutetime_to_nanoseconds(abs, &ns);
	return ns;
}

void
qwzmac_delay_us(unsigned int us)
{
	IODelay(us);
}

/* Threads. */

struct qwzmac_thread_arg {
 void (*fn)(void *);
 void *arg;
 qwzmac_call_t tc;
 qwzmac_thread_arg *next;
};
static qwzmac_thread_arg *gThreads;
static bool gThreadsDead;
static void qwzmac_thread_main(thread_call_param_t p, thread_call_param_t)
{
 auto job = static_cast<qwzmac_thread_arg *>(p);
 job->fn(job->arg);
}
unsigned long qwzmac_thread_self(void) { return (unsigned long)current_thread(); }
int qwzmac_thread_start(void (*fn)(void *), void *arg)
{
 auto job = static_cast<qwzmac_thread_arg *>(IOMalloc(sizeof(qwzmac_thread_arg)));
 if (!job) return ENOMEM;
 job->fn=fn; job->arg=arg;
 job->tc=qwzmac_call_allocate(qwzmac_thread_main, job);
 if (!job->tc) { IOFree(job,sizeof(*job)); return ENOMEM; }
 qwzmac_spl_lock();
 if (gThreadsDead) {
  qwzmac_spl_unlock(); qwzmac_call_free(job->tc); IOFree(job,sizeof(*job)); return ENXIO;
 }
 job->next=gThreads; gThreads=job;
 qwzmac_call_enter(job->tc);
 qwzmac_spl_unlock();
 return 0;
}
static void qwzmac_threads_fini()
{
 qwzmac_spl_lock(); gThreadsDead=true;
 auto list=gThreads; gThreads=nullptr; qwzmac_spl_unlock();
 while (list) {
  auto next=list->next;
  qwzmac_call_cancel_wait(list->tc);
  qwzmac_call_free(list->tc);
  IOFree(list,sizeof(*list)); list=next;
 }
 gThreadsDead=false;
}

/* Stop IRQ callbacks and wait for an action already dispatched on the workloop.
 * Called without spl, while the softc and its DMA storage are still alive. */
void qwzmac_irqs_quiesce(void)
{
 for (int i=0;i<QWZMAC_MAX_INTR;++i) {
  auto ih=&gIntr[i];
  if (!ih->src) continue;
  qwzmac_spl_lock(); ih->dying=true; ih->src->disable(); qwzmac_spl_unlock();
  gWorkLoop->removeEventSource(ih->src);
  ih->src->release(); ih->src=nullptr;
 }
}

/* DMA memory. */

int
qwzmac_dma_alloc(size_t size, size_t align, uint64_t lo, uint64_t hi,
    int canwait, void **cookie, void **va, uint64_t *pa)
{
	IOBufferMemoryDescriptor *md;
	mach_vm_address_t mask;
	IOByteCount seglen, off;
	addr64_t base, seg;

	(void)canwait;
	if (align < PAGE_SIZE || (align & (align - 1)) != 0 || lo != 0 ||
	    hi < size)
		return EINVAL;

	/* Physical mask: the address range and the alignment in one. */
	mask = (mach_vm_address_t)hi & ~((mach_vm_address_t)align - 1);
	md = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task,
	    kIODirectionInOut | kIOMemoryPhysicallyContiguous, size, mask);
	if (md == nullptr)
		return ENOMEM;
	if (md->prepare() != kIOReturnSuccess) {
		md->release();
		return ENOMEM;
	}

	base = md->getPhysicalSegment(0, &seglen, kIOMemoryMapperNone);
	/* Walk the whole buffer: it must really be one physical run. */
	for (off = 0; off < size; off += seglen) {
		seg = md->getPhysicalSegment(off, &seglen, kIOMemoryMapperNone);
		if (seg == 0 || seglen == 0 || seg != base + off) {
			QLOG("DMA buffer not contiguous at +0x%llx "
			    "(0x%llx != 0x%llx)", (unsigned long long)off,
			    (unsigned long long)seg,
			    (unsigned long long)(base + off));
			md->complete();
			md->release();
			return ENOMEM;
		}
	}
	if (base < lo || base + size - 1 > hi || (base & (align - 1)) != 0) {
		QLOG("DMA buffer 0x%llx+0x%zx outside mask 0x%llx",
		    (unsigned long long)base, size, (unsigned long long)mask);
		md->complete();
		md->release();
		return ENOMEM;
	}

	*cookie = md;
	*va = md->getBytesNoCopy();
	*pa = base;
	return 0;
}

void
qwzmac_dma_free(void *cookie)
{
	IOBufferMemoryDescriptor *md = (IOBufferMemoryDescriptor *)cookie;

	if (md == nullptr)
		return;
	md->complete();
	md->release();
}

/* PCI. */

uint32_t
qwzmac_pci_conf_read(void *dev, int reg)
{
	IOPCIDevice *pci = (IOPCIDevice *)dev;

	return pci->extendedConfigRead32((IOByteCount)reg);
}

void
qwzmac_pci_conf_write(void *dev, int reg, uint32_t val)
{
	IOPCIDevice *pci = (IOPCIDevice *)dev;

	pci->extendedConfigWrite32((IOByteCount)reg, val);
}

int
qwzmac_pci_map_bar(void *dev, int reg, uintptr_t *va, uint64_t *pa,
    uint64_t *size)
{
	IOPCIDevice *pci = (IOPCIDevice *)dev;
	IOMemoryMap *map;
	int idx = (reg - kIOPCIConfigBaseAddress0) / 4;

	if (idx < 0 || idx >= 6)
		return EINVAL;
	if (gBarMap[idx] == nullptr) {
		pci->setMemoryEnable(true);
		map = pci->mapDeviceMemoryWithRegister((UInt8)reg,
		    kIOMapInhibitCache);
		if (map == nullptr) {
			QLOG("cannot map BAR at 0x%x", reg);
			return ENXIO;
		}
		gBarMap[idx] = map;
	}
	map = gBarMap[idx];
	*va = (uintptr_t)map->getVirtualAddress();
	*pa = map->getPhysicalAddress();
	*size = map->getLength();
	QLOG("BAR 0x%x: phys 0x%llx size 0x%llx va 0x%lx", reg,
	    (unsigned long long)*pa, (unsigned long long)*size,
	    (unsigned long)*va);
	return 0;
}

void
qwzmac_pci_unmap_bar(void *dev, int reg)
{
	int idx = (reg - kIOPCIConfigBaseAddress0) / 4;

	(void)dev;
	if (idx >= 0 && idx < 6 && gBarMap[idx] != nullptr) {
		gBarMap[idx]->release();
		gBarMap[idx] = nullptr;
	}
}

int
qwzmac_pci_msi_index(void *dev)
{
	IOPCIDevice *pci = (IOPCIDevice *)dev;
	int type;

	for (int i = 0; i < 16; i++) {
		if (pci->getInterruptType(i, &type) != kIOReturnSuccess)
			break;
		if (type & kIOInterruptTypePCIMessaged)
			return i;
	}
	QLOG("no MSI interrupt source");
	return -1;
}

static bool
qwzmac_intr_filter(OSObject *owner, IOFilterInterruptEventSource *src)
{
	(void)owner; (void)src;
	return true;	/* MSI: nothing to acknowledge at this level */
}

static void
qwzmac_intr_action(OSObject *owner, IOInterruptEventSource *src, int count)
{
	(void)owner;
	for (int i = 0; i < QWZMAC_MAX_INTR; i++) {
		qwzmac_intr *ih = &gIntr[i];

		if (ih->src != src)
			continue;
		ih->count++;
		if (ih->count <= 3 || (ih->count % 10000) == 0)
			QLOG("interrupt %s #%llu (%d coalesced)", ih->name,
			    (unsigned long long)ih->count, count);
		qwzmac_spl_lock();
		if (!ih->dying) {
			gActiveIntr = ih;
			gActiveIntrThread = qwzmac_thread_self();
			gIntrRepoll = false;
			ih->fn(ih->arg);
			/* A software signal survives MSI coalescing; returning from the
			 * action releases spl before the next batch. Never recurse into
			 * the handler or wait for a fresh hardware edge to finish RX. */
			if (gIntrRepoll && !ih->dying) ih->src->signalInterrupt();
			gActiveIntr = nullptr;
			gActiveIntrThread = 0;
			gIntrRepoll = false;
		}
		qwzmac_spl_unlock();
		return;
	}
}

void *
qwzmac_pci_intr_establish(void *dev, int index, int (*fn)(void *),
    void *arg, const char *name)
{
	IOPCIDevice *pci = (IOPCIDevice *)dev;
	qwzmac_intr *ih = nullptr;

	for (int i = 0; i < QWZMAC_MAX_INTR; i++) {
		if (gIntr[i].src == nullptr) {
			ih = &gIntr[i];
			break;
		}
	}
	if (ih == nullptr)
		return nullptr;

	ih->fn = fn;
	ih->arg = arg;
	ih->index = index;
	ih->count = 0;
	ih->dying = false;
	strlcpy(ih->name, name ? name : "?", sizeof(ih->name));
	ih->src = IOFilterInterruptEventSource::filterInterruptEventSource(
	    gOwner, qwzmac_intr_action, qwzmac_intr_filter, pci, index);
	if (ih->src == nullptr) {
		QLOG("cannot create interrupt source %d", index);
		return nullptr;
	}
	if (gWorkLoop->addEventSource(ih->src) != kIOReturnSuccess) {
		QLOG("cannot add interrupt source %d", index);
		ih->src->release();
		ih->src = nullptr;
		return nullptr;
	}
	ih->src->enable();
	QLOG("interrupt %s established on index %d", ih->name, index);

	/* What IOPCIFamily programmed; qwz reads the same registers. */
	IOByteCount msi = 0;
	if (pci->extendedFindPCICapability(kIOPCIMSICapability, &msi) && msi) {
		UInt16 ctl = pci->configRead16(msi + 2);
		bool is64 = (ctl & 0x80) != 0;
		UInt32 lo = pci->configRead32(msi + 4);
		UInt32 hi = is64 ? pci->configRead32(msi + 8) : 0;
		UInt16 data = pci->configRead16(msi + (is64 ? 12 : 8));
		QLOG("MSI ctl 0x%04x (enabled=%d, %d of %d vectors) addr 0x%08x%08x"
		    " data 0x%04x", ctl, ctl & 1, 1 << ((ctl >> 4) & 7),
		    1 << ((ctl >> 1) & 7), hi, lo, data);
	}
	return ih;
}

void
qwzmac_pci_intr_disestablish(void *dev, void *cookie)
{
	qwzmac_intr *ih = (qwzmac_intr *)cookie;

	(void)dev;
	if (ih == nullptr || ih->src == nullptr || ih->dying)
		return;
	ih->dying = true;
	ih->src->disable();
	/*
	 * removeEventSource() waits for a running action, and the action may
	 * be waiting for the spl lock we hold: leave removal to os_fini.
	 */
	if (qwzmac_spl_held()) {
		QLOG("interrupt %s disabled; removal deferred", ih->name);
		return;
	}
	gWorkLoop->removeEventSource(ih->src);
	ih->src->release();
	ih->src = nullptr;
	QLOG("interrupt %s removed after %llu interrupts", ih->name,
	    (unsigned long long)ih->count);
}

/* Embedded firmware (kext/firmware.S). */

extern "C" {
extern const uint8_t nfa_amss[], nfa_amss_end[];
extern const uint8_t nfa_m3[], nfa_m3_end[];
extern const uint8_t nfa_board2[], nfa_board2_end[];
extern const uint8_t nfa_regdb[], nfa_regdb_end[];
}
static const struct { const char *name; const uint8_t *start, *end; } gFirmware[] = {
    { "qwx-wcn6855-hw2.0-amss", nfa_amss, nfa_amss_end },
    { "qwx-wcn6855-hw2.0-m3", nfa_m3, nfa_m3_end },
    { "qwx-wcn6855-hw2.0-board-2", nfa_board2, nfa_board2_end },
    { "qwx-wcn6855-hw2.0-regdb", nfa_regdb, nfa_regdb_end },
    { "qwx-wcn6855-hw2.1-amss", nfa_amss, nfa_amss_end },
    { "qwx-wcn6855-hw2.1-m3", nfa_m3, nfa_m3_end },
    { "qwx-wcn6855-hw2.1-board-2", nfa_board2, nfa_board2_end },
    { "qwx-wcn6855-hw2.1-regdb", nfa_regdb, nfa_regdb_end },
};

int
qwzmac_firmware_get(const char *name, const uint8_t **data, size_t *len)
{
	for (size_t i = 0; i < sizeof(gFirmware) / sizeof(gFirmware[0]); i++) {
		if (strcmp(name, gFirmware[i].name) == 0) {
			*data = gFirmware[i].start;
			*len = (size_t)(gFirmware[i].end - gFirmware[i].start);
			return 0;
		}
	}
	return ENOENT;
}

/* Randomness. */

void
qwzmac_random_buf(void *buf, size_t len)
{
	read_random(buf, (u_int)len);
}
