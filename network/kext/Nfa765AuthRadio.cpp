/* SAE radio orchestration. GPL-2.0-only. Never call a radio function while
 * holding fAuthLock: RX/WMI callbacks acquire it with spl already held. */
#include "Nfa765Wifi.h"
#include "../auth/nfa_auth_mgmt.h"
#include <kern/clock.h>
static uint64_t radio_now_ms()
{
    uint64_t ns;absolutetime_to_nanoseconds(mach_absolute_time(),&ns);
    return ns/1000000U;
}
bool Nfa765Wifi::authPrepare(const qwzmac_native_join &r)
{
    if (!fAuth || !fAuthLock || r.secured!=2 || !r.password_len ||
        r.password_len>sizeof(r.password) || !r.ssid_len || r.ssid_len>32 ||
        (r.bssid[0]&1)) return false;
    uint8_t own[6];
    if (qwzmac_qwz_active_mac(fQwz,own)) return false;
    IOLockLock(fAuthLock);
    bool ok=fAuth->enabled && fAuth->owner && fAuth->phase==NFA_AUTH_IDLE;
    nfa_auth_wipe(&fAuthPrepared,sizeof(fAuthPrepared));
    if (ok) {
        auto &p=fAuthPrepared;p.identity.frequency_mhz=r.frequency_mhz;
        memcpy(p.identity.own,own,6);memcpy(p.identity.peer,r.bssid,6);
        memcpy(p.identity.ssid,r.ssid,r.ssid_len);p.identity.ssid_len=r.ssid_len;
        memcpy(p.password,r.password,r.password_len);p.passwordLength=r.password_len;
        p.deadline=radio_now_ms()+10000;
    }
    IOLockUnlock(fAuthLock);return ok;
}
uint64_t Nfa765Wifi::netAuthReady(void *cookie, const uint8_t own[6],
    const uint8_t peer[6], unsigned frequency)
{
    auto me=static_cast<Nfa765Wifi *>(cookie);
    if (!me->fAuth || !me->fAuthLock) return 0;
    IOLockLock(me->fAuthLock);
    auto &p=me->fAuthPrepared;uint64_t gen=0,now=radio_now_ms();
    if (p.passwordLength && now<p.deadline &&
        frequency==p.identity.frequency_mhz && !memcmp(own,p.identity.own,6) &&
        !memcmp(peer,p.identity.peer,6))
        (void)nfa_auth_broker_begin(me->fAuth,&p.identity,p.password,p.passwordLength,now,&gen);
    nfa_auth_wipe(&p,sizeof(p));me->fAuthRxLogs=0;
    IOLockUnlock(me->fAuthLock);return gen;
}
void Nfa765Wifi::netAuthRx(void *cookie, uint64_t generation, unsigned frequency,
    const uint8_t *frame, size_t length)
{
    auto me=static_cast<Nfa765Wifi *>(cookie);
    if (!me->fAuth || !me->fAuthLock) return;
    IOLockLock(me->fAuthLock);
    int rc=nfa_auth_broker_rx_mpdu(me->fAuth,generation,frequency,frame,length,radio_now_ms());
    if (!rc && ++me->fAuthRxLogs<=12)
        QLOG("SAE RX generation=%llu sequence=%u status=%u length=%zu",
            (unsigned long long)generation,frame[26]|frame[27]<<8,frame[28]|frame[29]<<8,length);
    IOLockUnlock(me->fAuthLock);
}
void Nfa765Wifi::netAuthTxStatus(void *cookie, uint64_t generation, uint32_t ticket, int success)
{
    auto me=static_cast<Nfa765Wifi *>(cookie);
    if (!me->fAuth || !me->fAuthLock) return;
    IOLockLock(me->fAuthLock);
    int rc=nfa_auth_broker_tx_status(me->fAuth,generation,ticket,success,radio_now_ms());
    IOLockUnlock(me->fAuthLock);
    if (!rc) QLOG("SAE TX completion generation=%llu ticket=%u success=%d",
        (unsigned long long)generation,ticket,success);
}
void Nfa765Wifi::authRadioPump()
{
    if (!fAuth || !fAuthLock) return;
    nfa_auth_tx tx={};nfa_auth_result result={};nfa_auth_identity id={};
    nfa_auth_status status={};uint32_t ticket=0;
    IOLockLock(fAuthLock);
    uint64_t now=radio_now_ms();
    if (fAuthPrepared.passwordLength && now>=fAuthPrepared.deadline)
        nfa_auth_wipe(&fAuthPrepared,sizeof(fAuthPrepared));
    nfa_auth_broker_status(fAuth,now,&status);
    uint64_t gen=status.generation;
    id=fAuth->identity;
    int haveTx=gen && status.phase!=NFA_AUTH_IDLE &&
        nfa_auth_broker_take_tx(fAuth,gen,now,&tx,&ticket)==NFA_AUTH_OK;
    int haveResult=gen && status.phase!=NFA_AUTH_IDLE &&
        nfa_auth_broker_take_result(fAuth,gen,&id,now,&result)==NFA_AUTH_OK;
    bool changed=gen!=fAuthLoggedGeneration || status.phase!=fAuthLoggedPhase;
    fAuthLoggedGeneration=gen;fAuthLoggedPhase=status.phase;
    IOLockUnlock(fAuthLock);
    if (changed) QLOG("SAE phase generation=%llu phase=%u reason=%u",
        (unsigned long long)gen,status.phase,status.reason);
    if (haveTx) {
        nfa_auth_mpdu frame={};
        int error=nfa_auth_mgmt_build(&id,&tx,0,&frame);
        if (!error) error=qwzmac_qwz_auth_tx(fQwz,gen,ticket,
            id.frequency_mhz,frame.bytes,frame.len);
        nfa_auth_wipe(&frame,sizeof(frame));
        /* Successful enqueue is NOT success; only the WMI callback is. */
        if (error) {
            QLOG("SAE radio enqueue failed generation=%llu ticket=%u errno=%d",
                (unsigned long long)gen,ticket,error);
            netAuthTxStatus(this,gen,ticket,0);
        }
    }
    if (haveResult) {
        int error=qwzmac_qwz_auth_complete(fQwz,gen,result.identity.own,
            result.identity.peer,result.identity.frequency_mhz,result.pmk,result.pmkid);
        QLOG("SAE verified; association submission generation=%llu errno=%d",
            (unsigned long long)gen,error);
        if (error) qwzmac_qwz_auth_abort(fQwz,gen);
    } else if (gen && status.phase==NFA_AUTH_IDLE) qwzmac_qwz_auth_abort(fQwz,gen);
    nfa_auth_wipe(&tx,sizeof(tx));nfa_auth_wipe(&result,sizeof(result));
    nfa_auth_wipe(&id,sizeof(id));
}
