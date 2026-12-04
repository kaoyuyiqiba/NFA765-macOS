/* NFA765 WCN6855 qwx port: Ethernet frontend and HeliPort management.
 * Derived from f0xeri/qwz-macos. SPDX-License-Identifier: GPL-2.0-only */
#include <IOKit/IOLib.h>
#include <IOKit/IONotifier.h>
#include <IOKit/IOMessage.h>
#include <IOKit/network/IONetworkData.h>
#include <IOKit/network/IOOutputQueue.h>
#include <IOKit/pwr_mgt/RootDomain.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <net/kpi_interface.h>
#include <sys/kpi_mbuf.h>
#include <kern/clock.h>
#include <kern/thread.h>
#include <sys/errno.h>
#include "Nfa765Wifi.h"
#include "../compat/include/qwzmac/flow_diag.h"
#include "../compat/include/qwzmac/tx_debug.h"
#include "../compat/include/qwzmac/tx_trace.h"
#include "../compat/include/qwzmac/sixghz.h"
#include "os_bridge.h"
OSDefineMetaClassAndStructors(Nfa765Wifi, IOEthernetController)
extern "C" uint32_t qwx_debug;
static constexpr size_t kFrameMax = 2304 + 14;

IOService *Nfa765Wifi::probe(IOService *provider, SInt32 *score)
{
 auto pci = OSDynamicCast(IOPCIDevice, provider);
 auto enabled = OSDynamicCast(OSBoolean, getProperty("NfaEnabled"));
 if ((enabled && !enabled->isTrue()) || !pci ||
     pci->configRead16(kIOPCIConfigVendorID) != 0x17cb ||
     pci->configRead16(kIOPCIConfigDeviceID) != 0x1103) return nullptr;
 return IOEthernetController::probe(provider, score);
}
bool Nfa765Wifi::createWorkLoop() { fWorkLoop = IOWorkLoop::workLoop(); return fWorkLoop; }
IOWorkLoop *Nfa765Wifi::getWorkLoop() const { return fWorkLoop; }
bool Nfa765Wifi::createMedium()
{
 auto dict = OSDictionary::withCapacity(1);
 if (!dict) return false;
 fMedium = IONetworkMedium::medium(kIOMediumEthernetAuto, 0);
 bool ok = fMedium && IONetworkMedium::addMedium(dict, fMedium) && publishMediumDictionary(dict);
 dict->release();
 return ok && setCurrentMedium(fMedium) && setSelectedMedium(fMedium);
}
bool Nfa765Wifi::configureInterface(IONetworkInterface *netif)
{
 if (!IOEthernetController::configureInterface(netif)) return false;
 auto nd = netif->getParameter(kIONetworkStatsKey);
 if (nd) fNetStats = (IONetworkStats *)nd->getBuffer();
 return true;
}
bool Nfa765Wifi::start(IOService *provider)
{
 auto enabled = OSDynamicCast(OSBoolean, getProperty("NfaEnabled"));
 if (enabled && !enabled->isTrue()) return false;
 if (!IOEthernetController::start(provider)) return false;
 fIfLock = IOLockAlloc();
 if (!fIfLock) { IOEthernetController::stop(provider); return false; }
 fAuthLock = IOLockAlloc();
 fAuth = static_cast<nfa_auth_broker *>(IOMalloc(sizeof(*fAuth)));
 if (!fAuthLock || !fAuth) goto fail;
 nfa_auth_broker_init(fAuth, getProperty("NfaSaeAuthTransport") == kOSBooleanTrue);
 bzero(&fAuthPrepared,sizeof(fAuthPrepared));
 if (fAuth->enabled) {
  fAuthTc = qwzmac_call_allocate(authTc, this);
  if (!fAuthTc) goto fail;
 }
 setProperty("NfaSaeAuthTransportVersion", NFA_AUTH_VERSION, 32);
 setProperty("NfaSaeRadioBackendReady", false);
 fPci = OSDynamicCast(IOPCIDevice, provider);
 if (!fPci || !fPci->open(this)) goto fail;
 fPciOpen = true;
 qwx_debug = 0;
 if (getProperty("NfaDebugLogging") == kOSBooleanTrue)
  if (auto mask = OSDynamicCast(OSNumber, getProperty("NfaDebugMask"))) qwx_debug = mask->unsigned32BitValue();
 {
  uint32_t peer=0xc0a832f0;unsigned port=5201;
  if (auto n=OSDynamicCast(OSNumber,getProperty("NfaTcpDebugPeer"))) peer=n->unsigned32BitValue();
  if (auto n=OSDynamicCast(OSNumber,getProperty("NfaTcpDebugPort"))) port=n->unsigned32BitValue();
  bool targeted=(qwx_debug&0x80000000U) && getProperty("NfaTcpDebug")==kOSBooleanTrue && peer && port && port<=65535;
  qwzmac_tx_debug_config(targeted,peer,port);
  qwzmac_tx_trace_config(targeted && getProperty("NfaTxTrace")==kOSBooleanTrue,peer,port);
 }
 qwzmac_6_scan_enabled = getProperty("Nfa6GHzScan") != kOSBooleanFalse;
 qwzmac_log_start(fPci); fLogInit = true;
 qwzmac_6_country_config(nullptr,0,qwzmac_country_name);
 if (auto country=OSDynamicCast(OSString,getProperty("CountryName"))) {
  if (!qwzmac_6_country_config(country->getCStringNoCopy(),country->getLength(),qwzmac_country_name))
   QLOG("CountryName ignored: expected two uppercase letters or 00");
 }
 QLOG("DEBUG %s; enabled, initializing WCN6855 (no boot arguments required)", QWZ_VERSION);
 fNativePreferred = getProperty("NfaNativeWifi") == kOSBooleanTrue;
 fRadioLock = IOSimpleLockAlloc();
 fFrontTc = qwzmac_call_allocate(frontTc, this);
 fFallbackTc = qwzmac_call_allocate(fallbackTc, this);
 if (!fRadioLock || !fFrontTc || !fFallbackTc || !createMedium()) goto fail;
 fLinkTc = qwzmac_call_allocate(linkTc, this);
 fDebugTc = qwzmac_call_allocate(debugTc, this);
 if (!fLinkTc || !fDebugTc || !qwzmac_os_init(this, fPci)) goto fail;
 fOsInit = true;
 fPci->setMemoryEnable(true);
 fPci->setBusMasterEnable(true);
 {
  qwzmac_netif_ops ops = {};
  ops.cookie = this; ops.ready = netReady; ops.input = netInput; ops.link = netLink; ops.radio = netRadio; ops.beacon = netBeacon; ops.tx_ready = netTxReady;
  if (fAuth->enabled) {ops.auth_ready=netAuthReady;ops.auth_rx=netAuthRx;ops.auth_tx_status=netAuthTxStatus;}
  if (qwzmac_qwz_attach(fPci, &ops, nullptr, &fQwz) != 0) goto fail;
  setProperty("NfaSaeRadioBackendReady", fAuth->enabled != 0);
  if (auto budget = OSDynamicCast(OSNumber, getProperty("NfaRxPollBudget"))) {
   if (qwzmac_qwz_set_rx_poll_budget(fQwz, budget->unsigned32BitValue()) != 0) goto fail;
  }
 }
 fPowerNotifier = registerPrioritySleepWakeInterest(powerMessage, this, nullptr);
 return true;
fail:
 cleanup(); IOEthernetController::stop(provider); return false;
}
bool Nfa765Wifi::clientEnter()
{
 if (!fIfLock) return false;
 IOLockLock(fIfLock);
 bool ok = !fStopping && fQwz && fReady;
 if (ok) ++fClientCalls;
 IOLockUnlock(fIfLock); return ok;
}
void Nfa765Wifi::clientExit()
{
 IOLockLock(fIfLock);
 if (--fClientCalls == 0) IOLockWakeup(fIfLock, &fClientCalls, false);
 IOLockUnlock(fIfLock);
}
void Nfa765Wifi::bsdName(char *buf, size_t len)
{
 IOLockLock(fIfLock); buf[0] = 0;
 if (fNetIf) snprintf(buf, len, "%s%u", fNetIf->getNamePrefix(), fNetIf->getUnitNumber());
 IOLockUnlock(fIfLock);
}
IOReturn Nfa765Wifi::requestHeliportMode()
{
 if (fFrontOn) return kIOReturnUnsupported; // No unverified live ownership transfer.
 publishEthernet();
 return fNetIf ? kIOReturnSuccess : kIOReturnNotReady;
}
void Nfa765Wifi::publishEthernet()
{
 IOLockLock(fIfLock);
 if (fStopping || !fReady || fFrontOn || fNetIf) { IOLockUnlock(fIfLock); return; }
 IOEthernetInterface *netif = nullptr;
 if (!attachInterface(reinterpret_cast<IONetworkInterface **>(&netif), false)) {
  IOLockUnlock(fIfLock); QLOG("network interface attachment failed"); return;
 }
 fNativePreferred = false;
 fNetIf = netif;
 setProperty("IOClass", "itlwm");
 setProperty("QwzDataOwner", "Ethernet/HeliPort");
 IOLockUnlock(fIfLock);
 setLinkStatus(kIONetworkLinkValid);
 netif->registerService(); registerService();
}
void Nfa765Wifi::fallbackTc(thread_call_param_t p, thread_call_param_t)
{
 auto me = static_cast<Nfa765Wifi *>(p);
 if (!me->clientEnter()) return;
 me->publishEthernet();
 me->clientExit();
}
void Nfa765Wifi::netReady(void *cookie, const uint8_t mac[6])
{
 auto me = static_cast<Nfa765Wifi *>(cookie);
 bool nonzero = false; for (unsigned i = 0; i < 6; ++i) nonzero |= mac[i] != 0;
 if (!nonzero || (mac[0] & 1)) { QLOG("firmware returned invalid station MAC"); return; }
 IOLockLock(me->fIfLock);
 if (me->fStopping) { IOLockUnlock(me->fIfLock); return; }
 bcopy(mac, me->fMac, 6); me->fReady = true;
 bool native = me->fNativePreferred;
 me->setProperty("NfaBackend", "OpenBSD qwx / WCN6855");
 IOLockUnlock(me->fIfLock);
 if (!native) me->publishEthernet();
 else {
  me->setProperty("QwzDataOwner", "waiting for native front");
  me->registerService();
  uint64_t deadline; clock_interval_to_deadline(15, kSecondScale, &deadline);
  qwzmac_call_enter_delayed(me->fFallbackTc, deadline);
 }
 QLOG("firmware ready; %s interface requested", native ? "native Wi-Fi" : "HeliPort");
 IOLockLock(me->fIfLock);
 if (!me->fStopping && me->fAuthTc) {
  uint64_t deadline; clock_interval_to_deadline(100, kMillisecondScale, &deadline);
  qwzmac_call_enter_delayed(me->fAuthTc, deadline);
 }
 if (!me->fStopping && (qwx_debug & 0x80000000U)) {
  uint64_t deadline; clock_interval_to_deadline(5,kSecondScale,&deadline);
  qwzmac_call_enter_delayed(me->fDebugTc,deadline);
 }
 IOLockUnlock(me->fIfLock);
}
void Nfa765Wifi::netInput(void *cookie, const void *frame, size_t len)
{
 auto me = static_cast<Nfa765Wifi *>(cookie);
 IOLockLock(me->fIfLock);
 if (!me->fStopping && me->fNativePreferred && me->fFrontOn && me->fFront.input) {
  auto front = me->fFront; ++me->fFrontCalls;
  IOLockUnlock(me->fIfLock);
  front.input(front.cookie, frame, len);
  IOLockLock(me->fIfLock);
  if (--me->fFrontCalls == 0) IOLockWakeup(me->fIfLock, &me->fFrontCalls, false);
  IOLockUnlock(me->fIfLock); return;
 }
 auto netif = me->fStopping ? nullptr : me->fNetIf;
 IOLockUnlock(me->fIfLock);
 if (!netif || len < 14 || len > kFrameMax || !netif->getIfnet()) return;
 mbuf_t m = me->allocatePacket(static_cast<UInt32>(len));
 if (m && mbuf_copyback(m, 0, len, frame, MBUF_DONTWAIT)) { me->freePacket(m); m = nullptr; }
 if (!m) { me->countStat(&IONetworkStats::inputErrors); ifnet_stat_increment_in(netif->getIfnet(),0,0,1); return; }
 me->countStat(&IONetworkStats::inputPackets);
 ifnet_stat_increment_in(netif->getIfnet(),1,static_cast<u_int32_t>(len),0);
 netif->inputPacket(m, static_cast<UInt32>(len));
}
void Nfa765Wifi::netLink(void *cookie, int up, uint64_t rate)
{
 auto me = static_cast<Nfa765Wifi *>(cookie);
 IOLockLock(me->fIfLock);
 if (!me->fStopping) { me->fLinkUp = up; me->fLinkBaudrate = rate; qwzmac_call_enter(me->fLinkTc); }
 IOLockUnlock(me->fIfLock);
}
void Nfa765Wifi::linkTc(thread_call_param_t p0, thread_call_param_t)
{
 auto me = static_cast<Nfa765Wifi *>(p0);
 if (!me->clientEnter()) return;
 IOLockLock(me->fIfLock); bool up = me->fLinkUp; IOLockUnlock(me->fIfLock);
 uint64_t current = up ? qwzmac_qwz_tx_rate(me->fQwz) : 0;
 me->setLinkStatus(kIONetworkLinkValid | (up ? kIONetworkLinkActive : 0), me->fMedium, current);
 me->clientExit();
}
void Nfa765Wifi::debugTc(thread_call_param_t p0, thread_call_param_t)
{
 auto me=static_cast<Nfa765Wifi *>(p0);
 if (!me->clientEnter()) return;
 qwzmac_6_diagnostics six={};
 if (!qwzmac_qwz_6_diagnostics(me->fQwz,&six)) {
  char report[1024];
  const auto &r=six.reg;
  snprintf(report,sizeof(report),"{\"version\":2,\"requested_country\":\"%s\",\"channel_count\":%u,\"bss_count\":%u,\"ticket\":%u,\"passive_only\":true,\"join_supported\":%s,\"reg_events\":%llu,\"reg_errors\":%llu,\"scan_requests\":%llu,\"rx_seen\":%llu,\"rx_rejected\":%llu,\"reg\":{\"reason\":%u,\"errno\":%u,\"event_bytes\":%u,\"fixed_bytes\":%u,\"rule_bytes\":%u,\"client_type\":%u,\"phy_id\":%u,\"status\":%u,\"alpha2_hex\":%u,\"n2\":%u,\"n5\":%u,\"ap_lpi\":%u,\"client_lpi\":[%u,%u],\"rule_index\":%u,\"rule_header\":%u}}",
   qwzmac_country_name,six.channel_count,six.bss_count,six.ticket,six.join_supported ? "true" : "false",six.reg_events,six.reg_errors,six.scan_requests,six.rx_seen,six.rx_rejected,
   r.reason,r.error,r.event_bytes,r.fixed_bytes,r.rule_bytes,r.client_type,r.phy_id,r.status,r.alpha2,
   r.n2,r.n5,r.ap_lpi,r.client_lpi[0],r.client_lpi[1],r.rule_index,r.rule_header);
  me->setProperty("Nfa6GHzDebug",report);
 }
 qwzmac_flow_diagnostics d={};
 if ((qwx_debug & 0x80000000U) && !qwzmac_qwz_flow_diagnostics(me->fQwz,&d)) {
  QLOG("flow state=%u tx=%llu retry=%llu err=%llu small=%llu rx=%llu small=%llu rxerr=%llu queued=%u fifo=%u/%u drops=%llu refill=%llu/%llu short=%llu",
   d.state,d.tx_bridge_accepted,d.tx_bridge_retries,d.tx_bridge_errors,d.tx_bridge_small,
   d.rx_bridge_packets,d.rx_bridge_small,d.rx_bridge_errors,d.tx_queued[0],d.fifo_len,d.fifo_maxlen,
   d.fifo_drops,d.rx_refill_posted,d.rx_refill_requested,d.rx_refill_shortfalls);
 }
 IOLockLock(me->fIfLock);
 if (!me->fStopping && (qwx_debug & 0x80000000U)) {
  uint64_t deadline; clock_interval_to_deadline(5,kSecondScale,&deadline);
  qwzmac_call_enter_delayed(me->fDebugTc,deadline);
 }
 IOLockUnlock(me->fIfLock);
 me->clientExit();
}
void Nfa765Wifi::countStat(UInt32 IONetworkStats::*field)
{ if (fNetStats) __atomic_fetch_add(&(fNetStats->*field), 1, __ATOMIC_RELAXED); }
UInt32 Nfa765Wifi::outputPacket(mbuf_t m, void *)
{
 if (!m) return kIOReturnOutputDropped;
 uint8_t frame[kFrameMax]; size_t len = mbuf_pkthdr_len(m);
 bool valid = len >= 14 && len <= sizeof(frame) && !mbuf_copydata(m,0,len,frame);
 freePacket(m);
 if (!valid || !clientEnter()) { countStat(&IONetworkStats::outputErrors); return kIOReturnOutputDropped; }
 int error = qwzmac_qwz_output(fQwz,frame,len);
 countStat(error ? &IONetworkStats::outputErrors : &IONetworkStats::outputPackets);
 clientExit(); return error ? kIOReturnOutputDropped : kIOReturnOutputSuccess;
}
IOReturn Nfa765Wifi::enable(IONetworkInterface *) { return kIOReturnSuccess; }
IOReturn Nfa765Wifi::disable(IONetworkInterface *) { return kIOReturnSuccess; }
IOReturn Nfa765Wifi::getHardwareAddress(IOEthernetAddress *addr) { bcopy(fMac,addr->bytes,6); return kIOReturnSuccess; }
IOReturn Nfa765Wifi::setPromiscuousMode(bool active) { return active ? kIOReturnUnsupported : kIOReturnSuccess; }
IOReturn Nfa765Wifi::setMulticastMode(bool) { return kIOReturnSuccess; }
IOReturn Nfa765Wifi::setMulticastList(IOEthernetAddress *, UInt32) { return kIOReturnSuccess; }
IOReturn Nfa765Wifi::selectMedium(const IONetworkMedium *medium) { return setSelectedMedium(medium) ? kIOReturnSuccess : kIOReturnError; }
const OSString *Nfa765Wifi::newVendorString() const { return OSString::withCString("Qualcomm"); }
const OSString *Nfa765Wifi::newModelString() const { return OSString::withCString("NFA765 WCN6855 (qwx DEBUG)"); }
IOReturn Nfa765Wifi::powerMessage(void *target, void *, UInt32 message, IOService *, void *, vm_size_t)
{
 auto me = static_cast<Nfa765Wifi *>(target);
 if (message == kIOMessageSystemWillSleep) me->authCancel(NFA_AUTH_REASON_SLEEP);
 if ((message == kIOMessageSystemWillRestart || message == kIOMessageSystemWillPowerOff) && me->clientEnter()) {
  me->authCancel(NFA_AUTH_REASON_STOP);
  qwzmac_qwz_shutdown(me->fQwz); me->clientExit();
 }
 return kIOReturnSuccess;
}
void Nfa765Wifi::cleanup()
{
 if (fIfLock) {
  IOLockLock(fIfLock); fStopping = true;
  while (fClientCalls) IOLockSleep(fIfLock,&fClientCalls,THREAD_UNINT);
  IOLockUnlock(fIfLock);
 }
 if (fAuthLock && fAuth) {
  IOLockLock(fAuthLock); nfa_auth_broker_stop(fAuth);
  nfa_auth_wipe(&fAuthPrepared,sizeof(fAuthPrepared));IOLockUnlock(fAuthLock);
 }
 if (fAuthTc) { qwzmac_call_cancel_wait(fAuthTc); qwzmac_call_free(fAuthTc); fAuthTc = nullptr; }
 if (fDebugTc) { qwzmac_call_cancel_wait(fDebugTc); qwzmac_call_free(fDebugTc); fDebugTc=nullptr; }
 if (fPowerNotifier) { fPowerNotifier->remove(); fPowerNotifier = nullptr; }
 if (fFallbackTc) { qwzmac_call_cancel_wait(fFallbackTc); qwzmac_call_free(fFallbackTc); fFallbackTc = nullptr; }
 if (fQwz) qwzmac_qwz_disconnect(fQwz);
 if (fIfLock) {
  IOLockLock(fIfLock); fFrontOn = false;
  while (fFrontCalls) IOLockSleep(fIfLock, &fFrontCalls, THREAD_UNINT);
  IOLockUnlock(fIfLock);
 }
 // Adapter detach joins firmware startup and removes all inbound callbacks.
 if (fQwz) { qwzmac_qwz_disconnect(fQwz); qwzmac_qwz_detach(fQwz); fQwz = nullptr; }
 // A still-running firmware startup can call radio even after disconnect.
 // Keep this worker and its queue alive until detach joins startup.
 if (fFrontTc) { qwzmac_call_cancel_wait(fFrontTc); qwzmac_call_free(fFrontTc); fFrontTc = nullptr; }
 if (fLinkTc) { qwzmac_call_cancel_wait(fLinkTc); qwzmac_call_free(fLinkTc); fLinkTc = nullptr; }
 if (fNetIf) { detachInterface(fNetIf, true); fNetIf->release(); fNetIf = nullptr; fNetStats = nullptr; }
 if (fRadioLock) { IOSimpleLockFree(fRadioLock); fRadioLock = nullptr; }
 if (fOsInit) { qwzmac_os_fini(); fOsInit = false; }
 if (fPciOpen) { fPci->setBusMasterEnable(false); fPci->close(this); fPciOpen = false; }
 fPci = nullptr;
 if (fLogInit) { qwzmac_log_stop(); fLogInit = false; }
}
void Nfa765Wifi::stop(IOService *provider) { cleanup(); IOEthernetController::stop(provider); }
void Nfa765Wifi::free()
{
 nfa_auth_wipe(&fAuthPrepared,sizeof(fAuthPrepared));
 if (fAuth) { nfa_auth_wipe(fAuth, sizeof(*fAuth)); IOFree(fAuth, sizeof(*fAuth)); fAuth = nullptr; }
 if (fAuthLock) { IOLockFree(fAuthLock); fAuthLock = nullptr; }
 if (fMedium) { fMedium->release(); fMedium = nullptr; }
 if (fWorkLoop) { fWorkLoop->release(); fWorkLoop = nullptr; }
 if (fIfLock) { IOLockFree(fIfLock); fIfLock = nullptr; }
 IOEthernetController::free();
}

int
Nfa765Wifi::dvPower(void *dev)
{
	Nfa765Wifi *me = (Nfa765Wifi *)dev;
	int on;

	if (!me->clientEnter())
		return 0;
	on = qwzmac_qwz_power(me->fQwz);
	me->clientExit();
	return on;
}

int
Nfa765Wifi::dvSetPower(void *dev, int on)
{
	Nfa765Wifi *me = (Nfa765Wifi *)dev;
	int error;

	if (!me->clientEnter())
		return ENXIO;
	if (!on) me->authCancel(NFA_AUTH_REASON_RADIO);
	if (!on && dvDataOwner(dev)) (void)qwzmac_qwz_native_leave(me->fQwz);
	error = qwzmac_qwz_set_power(me->fQwz, on);
	me->clientExit();
	return error;
}

int
Nfa765Wifi::dvHwAddress(void *dev, uint8_t mac[6])
{
	Nfa765Wifi *me = (Nfa765Wifi *)dev;
	uint8_t any = 0;

	for (unsigned i = 0; i < sizeof(me->fMac); i++)
		any |= me->fMac[i];
	if (!any)
		return ENXIO;	/* before netReady() */
	bcopy(me->fMac, mac, sizeof(me->fMac));
	return 0;
}

void
Nfa765Wifi::dvFwVersion(void *dev, char *buf, size_t len)
{
	Nfa765Wifi *me = (Nfa765Wifi *)dev;

	if (len > 0)
		buf[0] = '\0';
	if (!me->clientEnter())
		return;
	qwzmac_qwz_fw_version(me->fQwz, buf, len);
	me->clientExit();
}

int
Nfa765Wifi::dvCountry(void *dev, char cc[3])
{
	Nfa765Wifi *me = (Nfa765Wifi *)dev;
	int error;

	cc[0] = '\0';
	if (!me->clientEnter())
		return ENXIO;
	error = qwzmac_qwz_country(me->fQwz, cc);
	me->clientExit();
	return error;
}

int
Nfa765Wifi::dvChannels(void *dev, qwzmac_chan *out, int max)
{
	Nfa765Wifi *me = (Nfa765Wifi *)dev;
	int n;

	if (!me->clientEnter())
		return 0;
	n = qwzmac_qwz_channels(me->fQwz, out, max);
	me->clientExit();
	return n;
}

int
Nfa765Wifi::dvStaInfo(void *dev, qwzmac_sta_info *si)
{
	Nfa765Wifi *me = (Nfa765Wifi *)dev;
	int error;

	if (!me->clientEnter()) {
		bzero(si, sizeof(*si));
		return ENXIO;
	}
	error = qwzmac_qwz_sta_info(me->fQwz, si);
	me->clientExit();
	return error;
}


int Nfa765Wifi::dvScanStart(void *dev, const qwzmac_scan_request *request, uint32_t *generation)
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	if (!me->clientEnter()) return ENXIO;
	int error = qwzmac_qwz_scan_start(me->fQwz, request, generation);
	me->clientExit();
	return error;
}
int Nfa765Wifi::dvScanPoll(void *dev, uint32_t generation)
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	if (!me->clientEnter()) return ENXIO;
	int error = qwzmac_qwz_scan_poll(me->fQwz, generation);
	me->clientExit();
	return error;
}
int Nfa765Wifi::dvScanSnapshot(void *dev, uint32_t ticket, qwzmac_scan_bss *out, int max)
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	if (!me->clientEnter()) return 0;
	int n = qwzmac_qwz_scan_snapshot(me->fQwz, ticket, out, max);
	me->clientExit();
	return n;
}

int Nfa765Wifi::dvScanProgress(void *dev, uint32_t ticket, qwzmac_scan_bss *out, int max)
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	if (!me->clientEnter()) return 0;
	int n = qwzmac_qwz_scan_progress(me->fQwz, ticket, out, max);
	me->clientExit();
	return n;
}

int Nfa765Wifi::dvSetMac(void *dev, const uint8_t mac[6])
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	if (!dvDataOwner(dev) || !me->clientEnter()) return ENXIO;
	me->authCancel(NFA_AUTH_REASON_MAC);
	int error = qwzmac_qwz_set_mac(me->fQwz, mac);
	me->clientExit();
	return error;
}
int Nfa765Wifi::dvDataOwner(void *dev)
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	IOLockLock(me->fIfLock);
	int owner = !me->fStopping && me->fNativePreferred && me->fFrontOn && me->fNetIf == nullptr;
	IOLockUnlock(me->fIfLock);
	return owner;
}
int Nfa765Wifi::dvJoin(void *dev, qwzmac_native_join *request)
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	if (!dvDataOwner(dev) || !me->clientEnter()) {
        nfa_auth_wipe(request,sizeof(*request)); return ENXIO;
	}
	me->authCancel(NFA_AUTH_REASON_NEW_JOIN);
    if (request->secured==2 && !me->authPrepare(*request)) {
        nfa_auth_wipe(request,sizeof(*request));me->clientExit();return EOPNOTSUPP;
    }
	int error = qwzmac_qwz_native_join(me->fQwz, request);
    if (error) me->authCancel(NFA_AUTH_REASON_FAILED);
	me->clientExit(); return error;
}
int Nfa765Wifi::dvLeave(void *dev)
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	if (!dvDataOwner(dev) || !me->clientEnter()) return ENXIO;
	me->authCancel(NFA_AUTH_REASON_LEAVE);
	int error = qwzmac_qwz_native_leave(me->fQwz);
	me->clientExit(); return error;
}
int Nfa765Wifi::dvJoinStatus(void *dev, qwzmac_native_status *status)
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	if (!me->clientEnter()) return ENXIO;
	int error = qwzmac_qwz_native_status(me->fQwz, status);
	me->clientExit(); return error;
}
int Nfa765Wifi::dvOutput(void *dev, const void *frame, size_t len)
{
	auto me = static_cast<Nfa765Wifi *>(dev);
	if (!dvDataOwner(dev) || !me->clientEnter()) return ENXIO;
	int error = qwzmac_qwz_output(me->fQwz, frame, len);
	me->clientExit(); return error;
}
