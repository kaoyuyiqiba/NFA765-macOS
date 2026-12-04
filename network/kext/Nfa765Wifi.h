/* NFA765 Ethernet/HeliPort frontend. SPDX-License-Identifier: GPL-2.0-only */
#ifndef NFA765_WIFI_H
#define NFA765_WIFI_H
#include <IOKit/IOService.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/network/IOEthernetController.h>
#include <IOKit/network/IOEthernetInterface.h>
#include <IOKit/network/IONetworkMedium.h>
#include <IOKit/network/IONetworkStats.h>
#include "os_bridge.h"
#include "airport_api.h"
#include "../compat/include/qwzmac/os.h"
#include "../compat/include/qwzmac/attach.h"
#include "../auth/nfa_auth_broker.h"
#define QLOG(fmt, ...) qwzmac_log("Nfa765Wifi: " fmt "\n", ##__VA_ARGS__)
struct IOExternalMethodArguments;
class Nfa765Wifi : public IOEthernetController {
 OSDeclareDefaultStructors(Nfa765Wifi)
public:
 IOService *probe(IOService *, SInt32 *) override;
 bool start(IOService *) override;
 void stop(IOService *) override;
 void free() override;
 bool createWorkLoop() override;
 IOWorkLoop *getWorkLoop() const override;
 bool configureInterface(IONetworkInterface *) override;
 IOReturn enable(IONetworkInterface *) override;
 IOReturn disable(IONetworkInterface *) override;
 IOReturn getHardwareAddress(IOEthernetAddress *) override;
 UInt32 outputPacket(mbuf_t, void *) override;
 IOReturn setPromiscuousMode(bool) override;
 IOReturn setMulticastMode(bool) override;
 IOReturn setMulticastList(IOEthernetAddress *, UInt32) override;
 IOReturn selectMedium(const IONetworkMedium *) override;
 const OSString *newVendorString() const override;
 const OSString *newModelString() const override;
 bool clientEnter();
 void clientExit();
 void *qwzDev() const { return fQwz; }
 void bsdName(char *, size_t);
 bool nativeDataMode() const { return fNativePreferred && !fNetIf; }
 using IOService::callPlatformFunction;
 IOReturn callPlatformFunction(const OSSymbol *, bool, void *, void *, void *, void *) override;
 IOReturn requestHeliportMode();
 IOReturn authRequest(uint64_t owner, uint32_t selector, IOExternalMethodArguments *);
 void authRelease(uint64_t owner);
 void authCancel(unsigned reason);
private:
 void publishEthernet();
 static void fallbackTc(thread_call_param_t, thread_call_param_t);
 static void netRadio(void *, int);
 static void netBeacon(void *);
 static void netTxReady(void *);
 static void frontTc(thread_call_param_t, thread_call_param_t);
 IOReturn frontConnect(const qwz_airport_front *, qwz_airport_driver *);
 IOReturn frontDisconnect(void *);
	static int dvPower(void *dev);
	static int dvSetPower(void *dev, int on);
	static int dvHwAddress(void *dev, uint8_t mac[6]);
	static void dvFwVersion(void *dev, char *buf, size_t len);
	static int dvCountry(void *dev, char cc[3]);
	static int dvChannels(void *dev, qwzmac_chan *out, int max);
	static int dvStaInfo(void *dev, qwzmac_sta_info *si);
	static int dvScanStart(void *, const qwzmac_scan_request *, uint32_t *);
	static int dvScanPoll(void *, uint32_t);
	static int dvScanSnapshot(void *, uint32_t, qwzmac_scan_bss *, int);
	static int dvScanProgress(void *, uint32_t, qwzmac_scan_bss *, int);
	static int dvSetMac(void *, const uint8_t[6]);
	static int dvDataOwner(void *);
	static int dvJoin(void *, qwzmac_native_join *);
	static int dvLeave(void *);
	static int dvJoinStatus(void *, qwzmac_native_status *);
	static int dvOutput(void *, const void *, size_t);
 bool createMedium();
 void cleanup();
 static void netReady(void *, const uint8_t[6]);
 static void netInput(void *, const void *, size_t);
 static void netLink(void *, int, uint64_t);
 static void linkTc(thread_call_param_t, thread_call_param_t);
 static void debugTc(thread_call_param_t, thread_call_param_t);
 static void authTc(thread_call_param_t, thread_call_param_t);
 bool authPrepare(const qwzmac_native_join &);
 void authRadioPump();
 static uint64_t netAuthReady(void *, const uint8_t[6], const uint8_t[6], unsigned);
 static void netAuthRx(void *, uint64_t, unsigned, const uint8_t *, size_t);
 static void netAuthTxStatus(void *, uint64_t, uint32_t, int);
 static IOReturn powerMessage(void *, void *, UInt32, IOService *, void *, vm_size_t);
 void countStat(UInt32 IONetworkStats::*);
 IOPCIDevice *fPci;
 void *fQwz;
 bool fOsInit, fLogInit, fPciOpen;
 IONotifier *fPowerNotifier;
 IOWorkLoop *fWorkLoop;
 IOLock *fIfLock;
 IOEthernetInterface *fNetIf;
 bool fStopping, fReady, fNativePreferred, fFrontOn;
 qwz_airport_front fFront;
 int fFrontCalls;
 qwzmac_call_t fFrontTc, fFallbackTc;
 IOSimpleLock *fRadioLock;
 enum { kRadioQueueSize = 16 };
 int fRadioQ[kRadioQueueSize];
 unsigned fRadioHead, fRadioTail;
 bool fBeaconPending, fTxReadyPending;
 int fClientCalls;
 IOLock *fAuthLock;
 nfa_auth_broker *fAuth;
 qwzmac_call_t fAuthTc;
 struct AuthPrepared {
    nfa_auth_identity identity;
    uint8_t password[128];
    uint16_t passwordLength;
    uint64_t deadline;
 } fAuthPrepared;
 uint32_t fAuthRxLogs;
 uint64_t fAuthLoggedGeneration;
 uint32_t fAuthLoggedPhase;
 IONetworkMedium *fMedium;
 uint8_t fMac[6];
 qwzmac_call_t fLinkTc, fDebugTc;
 int fLinkUp;
 uint64_t fLinkBaudrate;
 IONetworkStats *fNetStats;
};
#endif
