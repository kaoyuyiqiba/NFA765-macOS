/* Foreground SAE authentication service, BSD-3-Clause (auth/LICENSE).
 * No passwords on the command line or direct radio controls.
 * --probe is read-only; --serve refuses a driver without a real radio backend.
 */
#include <IOKit/IOKitLib.h>
#include <mach/mach_time.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <signal.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../auth/nfa_auth_worker.h"
static volatile sig_atomic_t stopping;
static void stop_signal(int sig) { (void)sig; stopping = 1; }
struct service {
    io_connect_t connection;
    struct nfa_auth_worker worker;
    struct nfa_auth_event event;
};
static uint64_t now_ms(void)
{
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    __uint128_t ns = (__uint128_t)mach_absolute_time() * tb.numer / tb.denom;
    return (uint64_t)(ns / 1000000U);
}
static int send_tx(void *cookie, const struct nfa_auth_tx *tx)
{
    struct service *s = cookie;
    kern_return_t kr=IOConnectCallStructMethod(s->connection, NFA_AUTH_TX, tx, sizeof(*tx), NULL, NULL);
    fprintf(stderr,"SAE TX generation=%llu sequence=%u status=%u bytes=%u ipc=0x%x\n",
        (unsigned long long)tx->generation,tx->body[2]|tx->body[3]<<8,
        tx->body[4]|tx->body[5]<<8,tx->body_len,kr);
    return kr != KERN_SUCCESS;
}
static int send_complete(void *cookie, const struct nfa_auth_completion *c)
{
    struct service *s = cookie;
    kern_return_t kr=IOConnectCallStructMethod(s->connection, NFA_AUTH_COMPLETE, c, sizeof(*c), NULL, NULL);
    fprintf(stderr,"SAE completion generation=%llu verified=%u ipc=0x%x\n",
        (unsigned long long)c->generation,c->success,kr);
    return kr != KERN_SUCCESS;
}
static io_connect_t open_service(void)
{
    io_iterator_t it = 0;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("Nfa765Wifi"), &it)) return 0;
    io_service_t dev; io_connect_t c = 0;
    while (!c && (dev = IOIteratorNext(it))) {
        if (IOServiceOpen(dev, mach_task_self(), NFA_AUTH_CLIENT_TYPE, &c)) c = 0;
        IOObjectRelease(dev);
    }
    IOObjectRelease(it); return c;
}
/* Darwin exposes mlockall but returns ENOSYS. Lock the long-lived IPC and
 * worker storage explicitly there; hostap/OpenSSL transient heap remains
 * pageable. Core dumps stay disabled, and all secret buffers are wiped.
 * Do not claim that a fallback locks every cryptographic allocation. */
static int lock_memory(struct service *s)
{
    if (!mlockall(MCL_CURRENT | MCL_FUTURE)) return 1;
#ifdef __APPLE__
    if (errno==ENOSYS) {
        if (mlock(s,sizeof(*s))) return 0;
        return 2;
    }
#endif
    return 0;
}
int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "--probe") && strcmp(argv[1], "--serve") && strcmp(argv[1], "--check-memory"))) {
        fprintf(stderr, "Usage: nfa-authd --probe | --serve | --check-memory\n"); return 2;
    }
    if (geteuid()) { fprintf(stderr, "SAE transport requires root.\n"); return 1; }
    struct rlimit core = {0, 0};
    if (setrlimit(RLIMIT_CORE, &core)) { perror("disable core dumps"); return 1; }
    struct service *s = calloc(1, sizeof(*s));
    if (!s) return 1;
    int rc = 1, claimed = 0, locked = 0;
    if (!strcmp(argv[1],"--check-memory")) {
        locked=lock_memory(s);
        if (!locked) perror("lock authentication memory");
        else { printf("SAE memory lock mode=%d (%s)\n",locked,
            locked==1 ? "all mappings" : "IPC and worker storage; transient crypto heap pageable"); rc=0; }
        goto done;
    }
    s->connection = open_service();
    if (!s->connection) { fprintf(stderr, "No compatible NFA765 SAE client.\n"); goto done; }
    struct nfa_auth_status status = {0}; size_t size = sizeof(status);
    kern_return_t kr = IOConnectCallStructMethod(s->connection, NFA_AUTH_STATUS, NULL, 0, &status, &size);
    if (kr || size != sizeof(status) || status.version != NFA_AUTH_VERSION || status.size != sizeof(status)) {
        fprintf(stderr, "SAE transport ABI unavailable (0x%x).\n", kr); goto done;
    }
    printf("SAE transport: enabled=%u radio_backend=%u phase=%u owner=%u\n",
        !!(status.features & NFA_AUTH_FEATURE_ENABLED), !!(status.features & NFA_AUTH_FEATURE_RADIO),
        status.phase, status.owner_present);
    if (!strcmp(argv[1], "--probe")) { rc = 0; goto done; }
    if ((status.features & (NFA_AUTH_FEATURE_ENABLED | NFA_AUTH_FEATURE_RADIO)) !=
        (NFA_AUTH_FEATURE_ENABLED | NFA_AUTH_FEATURE_RADIO)) {
        fprintf(stderr, "Radio authentication/association is not implemented; refusing service mode.\n"); goto done;
    }
    locked=lock_memory(s);
    if (!locked) { perror("lock authentication memory"); goto done; }
    struct sigaction sa = {0}; sa.sa_handler = stop_signal; sigemptyset(&sa.sa_mask);
    if (sigaction(SIGTERM, &sa, NULL) || sigaction(SIGINT, &sa, NULL) || sigaction(SIGHUP, &sa, NULL)) goto done;
    if (nfa_auth_worker_init(&s->worker, s, send_tx, send_complete)) goto done;
    kr = IOConnectCallStructMethod(s->connection, NFA_AUTH_CLAIM, NULL, 0, NULL, NULL);
    if (kr) { fprintf(stderr, "SAE ownership unavailable (0x%x).\n", kr); goto done; }
    claimed = 1;
    printf("SAE service ready; group=19 H2E=1 memory_mode=%d\n",locked);
    fflush(stdout);
    rc = 0;
    while (!stopping) {
        size = sizeof(s->event);
        kr = IOConnectCallStructMethod(s->connection, NFA_AUTH_NEXT, NULL, 0, &s->event, &size);
        if (kr == kIOReturnNotReady) {
            nfa_auth_wipe(&s->event, sizeof(s->event));
            if (nfa_auth_worker_tick(&s->worker, now_ms()))
                fprintf(stderr,"SAE retry/timeout failed; waiting for a fresh join.\n");
            usleep(50000); continue;
        }
        if (kr || size != sizeof(s->event)) {
            fprintf(stderr, "SAE transport stopped (0x%x).\n", kr); rc = 1; break;
        }
        /* Report no frame payloads, keys, passwords or SSIDs. */
        fprintf(stderr,"SAE event generation=%llu id=%llu kind=%u reason=%u bytes=%u\n",
            (unsigned long long)s->event.generation,(unsigned long long)s->event.event_id,
            s->event.kind,s->event.reason,s->event.body_len);
        if (nfa_auth_worker_event(&s->worker, &s->event, now_ms()))
            fprintf(stderr, "SAE request failed; waiting for a fresh join.\n");
        (void)nfa_auth_worker_tick(&s->worker, now_ms());
        usleep(10000);
    }
done:
    nfa_auth_worker_destroy(&s->worker);
    nfa_auth_wipe(&s->event, sizeof(s->event));
    if (claimed) (void)IOConnectCallStructMethod(s->connection, NFA_AUTH_RELEASE, NULL, 0, NULL, NULL);
    if (s->connection) IOServiceClose(s->connection);
    nfa_auth_wipe(s, sizeof(*s));
    if (locked==2) munlock(s,sizeof(*s));
    if (locked==1) munlockall();
    free(s);
    return rc;
}
