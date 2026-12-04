/*
 * QwzWifi: lifecycle of the IOKit side of qwzmac/os.h.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef _QWZWIFI_OS_BRIDGE_H_
#define _QWZWIFI_OS_BRIDGE_H_

#include <IOKit/IOLib.h>
#include <kern/thread_call.h>

class IOService;
class IOPCIDevice;

/* Public IOKit callout. Each call has its own gate so sleeping taskq/proc
 * callbacks never prevent another call from delivering a wakeup. */
struct qwzmac_call;
using qwzmac_call_t = qwzmac_call *;
qwzmac_call_t qwzmac_call_allocate(thread_call_func_t, void *);
bool qwzmac_call_enter_delayed(qwzmac_call_t, uint64_t);
bool qwzmac_call_enter(qwzmac_call_t);
bool qwzmac_call_cancel(qwzmac_call_t);
bool qwzmac_call_cancel_wait(qwzmac_call_t);
bool qwzmac_call_free(qwzmac_call_t);

bool	qwzmac_os_init(IOService *owner, IOPCIDevice *pci);
void	qwzmac_os_fini(void);

/* Internal bridge components; locks outlive timers. */
unsigned qwzmac_spl_drop_all(void);
void qwzmac_spl_restore(unsigned);
bool	qwzmac_spl_init(void);
void	qwzmac_spl_fini(void);
bool	qwzmac_timers_init(void);
void	qwzmac_timers_fini(void);

/*
 * qwzlog.cpp: publish the driver log as the "QwzLog" property of owner (the
 * PCI device). qwzmac_log_stop() must run before the kext can go away.
 */
void	qwzmac_log_start(IOService *owner);
void	qwzmac_log_publish(void);
void	qwzmac_log_stop(void);

#endif /* _QWZWIFI_OS_BRIDGE_H_ */
