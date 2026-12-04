/* Native front seam. No IO80211 ABI crosses into the hardware backend.
 * SPDX-License-Identifier: GPL-2.0-only */
#include "Nfa765Wifi.h"
#include <libkern/c++/OSSymbol.h>
#include <kern/thread.h>

IOReturn Nfa765Wifi::callPlatformFunction(const OSSymbol *name, bool wait,
 void *p1, void *p2, void *p3, void *p4)
{
 if (name && name->isEqualTo(QWZ_AIRPORT_CONNECT))
  return frontConnect(static_cast<const qwz_airport_front *>(p1), static_cast<qwz_airport_driver *>(p2));
 if (name && name->isEqualTo(QWZ_AIRPORT_DISCONNECT)) return frontDisconnect(p1);
 if (name && name->isEqualTo(QWZ_AIRPORT_UNAVAILABLE)) {
  QLOG("native front unavailable: %s", p1 ? static_cast<const char *>(p1) : "unknown");
  // Serialize publication on the separate fallback gate.
  if (fFallbackTc) qwzmac_call_enter(fFallbackTc);
  return kIOReturnSuccess;
 }
 return IOEthernetController::callPlatformFunction(name, wait, p1, p2, p3, p4);
}

IOReturn Nfa765Wifi::frontConnect(const qwz_airport_front *front, qwz_airport_driver *driver)
{
 if (!front || !driver || !front->event || !front->input ||
  front->version != QWZ_AIRPORT_API_VERSION || driver->version != QWZ_AIRPORT_API_VERSION ||
  front->size != sizeof(*front) || driver->size != sizeof(*driver)) return kIOReturnBadArgument;
 IOLockLock(fIfLock);
 if (fStopping || !fReady || !fNativePreferred || fNetIf || fFrontOn) {
  IOLockUnlock(fIfLock); return kIOReturnNotReady;
 }
 fFront = *front; fFrontOn = true;
 IOLockUnlock(fIfLock);
 driver->dev = this;
 driver->power = dvPower; driver->set_power = dvSetPower;
 driver->hw_address = dvHwAddress; driver->fw_version = dvFwVersion;
 driver->country = dvCountry; driver->channels = dvChannels; driver->sta_info = dvStaInfo;
 driver->scan_start = dvScanStart; driver->scan_poll = dvScanPoll;
 driver->scan_snapshot = dvScanSnapshot; driver->scan_progress = dvScanProgress;
 driver->data_owner = dvDataOwner; driver->set_mac = dvSetMac;
 driver->join = dvJoin; driver->leave = dvLeave; driver->join_status = dvJoinStatus;
 driver->output = dvOutput;
 setProperty("QwzDataOwner", "native Wi-Fi");
 netRadio(this, qwzmac_qwz_power(fQwz) ? QWZMAC_RADIO_UP : QWZMAC_RADIO_DOWN);
 return kIOReturnSuccess;
}

IOReturn Nfa765Wifi::frontDisconnect(void *cookie)
{
 IOLockLock(fIfLock);
 if (!fFrontOn || fFront.cookie != cookie) { IOLockUnlock(fIfLock); return kIOReturnNotOpen; }
 fFrontOn = false;
 while (fFrontCalls) IOLockSleep(fIfLock, &fFrontCalls, THREAD_UNINT);
 bzero(&fFront, sizeof(fFront));
 IOLockUnlock(fIfLock);
 // The native front may still be tearing down its BSD endpoint. A caller
 // can request HeliPort later; never create competing endpoints here.
 authCancel(NFA_AUTH_REASON_FRONT);
 setProperty("QwzDataOwner", "native front disconnected");
 return kIOReturnSuccess;
}

void Nfa765Wifi::netRadio(void *cookie, int state)
{
 auto me = static_cast<Nfa765Wifi *>(cookie);
 IOSimpleLockLock(me->fRadioLock);
 if (me->fRadioTail - me->fRadioHead == kRadioQueueSize) ++me->fRadioHead;
 me->fRadioQ[me->fRadioTail++ % kRadioQueueSize] = state;
 IOSimpleLockUnlock(me->fRadioLock);
 qwzmac_call_enter(me->fFrontTc);
}
void Nfa765Wifi::netBeacon(void *cookie)
{
 auto me = static_cast<Nfa765Wifi *>(cookie);
 IOSimpleLockLock(me->fRadioLock); me->fBeaconPending = true; IOSimpleLockUnlock(me->fRadioLock);
 qwzmac_call_enter(me->fFrontTc);
}
void Nfa765Wifi::netTxReady(void *cookie)
{
 auto me = static_cast<Nfa765Wifi *>(cookie);
 IOSimpleLockLock(me->fRadioLock); me->fTxReadyPending = true; IOSimpleLockUnlock(me->fRadioLock);
 qwzmac_call_enter(me->fFrontTc);
}
void Nfa765Wifi::frontTc(thread_call_param_t p, thread_call_param_t)
{
 auto me = static_cast<Nfa765Wifi *>(p);
 for (;;) {
  int state = 0, event;
  IOSimpleLockLock(me->fRadioLock);
  if (me->fRadioHead != me->fRadioTail) {
   state = me->fRadioQ[me->fRadioHead++ % kRadioQueueSize]; event = QWZ_AIRPORT_EV_RADIO;
  } else if (me->fBeaconPending) { me->fBeaconPending = false; event = QWZ_AIRPORT_EV_BEACON; }
  else if (me->fTxReadyPending) { me->fTxReadyPending = false; event = QWZ_AIRPORT_EV_TX_READY; }
  else { IOSimpleLockUnlock(me->fRadioLock); return; }
  IOSimpleLockUnlock(me->fRadioLock);
  IOLockLock(me->fIfLock);
  if (!me->fFrontOn || me->fStopping) { IOLockUnlock(me->fIfLock); continue; }
  auto front = me->fFront; ++me->fFrontCalls;
  IOLockUnlock(me->fIfLock);
  // Outside the net80211 spl and fIfLock: the receiver may enter its gate.
  front.event(front.cookie, event, &state, sizeof(state));
  IOLockLock(me->fIfLock);
  if (--me->fFrontCalls == 0) IOLockWakeup(me->fIfLock, &me->fFrontCalls, false);
  IOLockUnlock(me->fIfLock);
 }
}
