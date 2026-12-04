/* Root-owned SAE transport. No radio or native-gate callbacks under its lock.
 * GPL-2.0-only. The default configuration leaves this development path disabled.
 */
#include "Nfa765Wifi.h"
#include <IOKit/IOUserClient.h>
#include <kern/clock.h>

static uint64_t auth_now_ms()
{
    uint64_t ns;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns / 1000000U;
}
static IOReturn auth_return(int error)
{
    switch (error) {
    case NFA_AUTH_OK: return kIOReturnSuccess;
    case NFA_AUTH_BAD_ARGUMENT: return kIOReturnBadArgument;
    case NFA_AUTH_DISABLED: return kIOReturnUnsupported;
    case NFA_AUTH_BUSY: return kIOReturnBusy;
    case NFA_AUTH_NOT_OWNER: return kIOReturnNotOpen;
    case NFA_AUTH_AGAIN: return kIOReturnNotReady;
    case NFA_AUTH_STALE: return kIOReturnAborted;
    case NFA_AUTH_EXPIRED: return kIOReturnTimeout;
    default: return kIOReturnError;
    }
}
IOReturn Nfa765Wifi::authRequest(uint64_t owner, uint32_t selector,
    IOExternalMethodArguments *args)
{
    if (!args || args->scalarInputCount || args->scalarOutputCount ||
        args->structureInputDescriptor || args->structureOutputDescriptor)
        return kIOReturnBadArgument;
    size_t input = 0, output = 0;
    switch (selector) {
    case NFA_AUTH_STATUS: output = sizeof(nfa_auth_status); break;
    case NFA_AUTH_CLAIM: case NFA_AUTH_RELEASE: break;
    case NFA_AUTH_NEXT: output = sizeof(nfa_auth_event); break;
    case NFA_AUTH_TX: input = sizeof(nfa_auth_tx); break;
    case NFA_AUTH_COMPLETE: input = sizeof(nfa_auth_completion); break;
    default: return kIOReturnUnsupported;
    }
    /* Exact inline sizes: never accept memory descriptors or partial secrets. */
    if (args->structureInputSize != input || args->structureOutputSize != output ||
        (input && !args->structureInput) || (output && !args->structureOutput))
        return kIOReturnBadArgument;
    if (output) bzero(args->structureOutput, output);
    if (!clientEnter()) return kIOReturnOffline;
    if (!fAuthLock || !fAuth) { clientExit(); return kIOReturnOffline; }
    IOLockLock(fAuthLock);
    uint64_t now = auth_now_ms();
    int error = NFA_AUTH_OK;
    switch (selector) {
    case NFA_AUTH_STATUS:
        nfa_auth_broker_status(fAuth, now, static_cast<nfa_auth_status *>(args->structureOutput));
        if (fAuth->enabled) static_cast<nfa_auth_status *>(args->structureOutput)->features|=NFA_AUTH_FEATURE_RADIO;
        break;
    case NFA_AUTH_CLAIM: error = nfa_auth_broker_claim(fAuth, owner); break;
    case NFA_AUTH_RELEASE:
        if (fAuth->owner != owner) error = NFA_AUTH_NOT_OWNER;
        else {
            nfa_auth_broker_release(fAuth,owner);
            nfa_auth_wipe(&fAuthPrepared,sizeof(fAuthPrepared));
        }
        break;
    case NFA_AUTH_NEXT:
        error = nfa_auth_broker_next(fAuth, owner, now, static_cast<nfa_auth_event *>(args->structureOutput)); break;
    case NFA_AUTH_TX: {
        nfa_auth_tx tx;
        bcopy(args->structureInput, &tx, sizeof(tx));
        error = nfa_auth_broker_tx(fAuth, owner, &tx, now);
        nfa_auth_wipe(&tx, sizeof(tx)); break;
    }
    case NFA_AUTH_COMPLETE: {
        nfa_auth_completion result;
        bcopy(args->structureInput, &result, sizeof(result));
        error = nfa_auth_broker_complete(fAuth, owner, &result, now);
        nfa_auth_wipe(&result, sizeof(result)); break;
    }
    }
    IOLockUnlock(fAuthLock);
    clientExit(); return auth_return(error);
}
void Nfa765Wifi::authRelease(uint64_t owner)
{
    /* May run after stop, when clientEnter is already closed. The client
     * retains this provider and the lock lives until provider free(). */
    if (!fAuthLock || !fAuth) return;
    IOLockLock(fAuthLock);
    if (fAuth->owner==owner) nfa_auth_wipe(&fAuthPrepared,sizeof(fAuthPrepared));
    nfa_auth_broker_release(fAuth,owner);IOLockUnlock(fAuthLock);
}
void Nfa765Wifi::authCancel(unsigned reason)
{
    if (!fAuthLock || !fAuth) return;
    IOLockLock(fAuthLock);nfa_auth_broker_cancel(fAuth,reason);
    nfa_auth_wipe(&fAuthPrepared,sizeof(fAuthPrepared));IOLockUnlock(fAuthLock);
}
void Nfa765Wifi::authTc(thread_call_param_t cookie, thread_call_param_t)
{
    auto me = static_cast<Nfa765Wifi *>(cookie);
    if (!me->clientEnter()) return;
    me->authRadioPump();
    nfa_auth_status status = {};
    IOLockLock(me->fAuthLock);
    nfa_auth_broker_status(me->fAuth, auth_now_ms(), &status);
    IOLockUnlock(me->fAuthLock);
    IOLockLock(me->fIfLock);
    if (!me->fStopping && (status.features & NFA_AUTH_FEATURE_ENABLED)) {
        uint64_t deadline;
        clock_interval_to_deadline(100, kMillisecondScale, &deadline);
        qwzmac_call_enter_delayed(me->fAuthTc, deadline);
    }
    IOLockUnlock(me->fIfLock);
    me->clientExit();
}
