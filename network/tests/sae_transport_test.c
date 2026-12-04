/* BSD-3-Clause (auth/LICENSE).
 * Production broker + worker + hostap exchange, without IOKit or a radio.
 * Synthetic credentials only. Tests ownership, rollback and secret lifetimes.
 */
#include "../auth/nfa_auth_broker.h"
#include "../auth/nfa_auth_worker.h"
#include "../auth/nfa_auth_mgmt.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(x) do { ++checks; assert(x); } while (0)
static const char password[] = "offline-sae-secret";
static int zero(const void *ptr, size_t len)
{
    const uint8_t *p = ptr;
    while (len--) if (*p++) return 0;
    return 1;
}
struct endpoint {
    struct nfa_auth_broker b;
    struct nfa_auth_worker w;
    struct nfa_auth_identity id;
    uint64_t owner, generation, now;
    unsigned fail_tx, completed, failed;
};
static int tx(void *cookie, const struct nfa_auth_tx *frame)
{
    struct endpoint *p = cookie;
    return p->fail_tx || nfa_auth_broker_tx(&p->b, p->owner, frame, p->now);
}
static int complete(void *cookie, const struct nfa_auth_completion *c)
{
    struct endpoint *p = cookie;
    if (c->success) ++p->completed; else ++p->failed;
    return nfa_auth_broker_complete(&p->b, p->owner, c, p->now);
}
static void init(struct endpoint *p, int reverse)
{
    memset(p, 0, sizeof(*p));
    p->id.own[0] = p->id.peer[0] = 2;
    p->id.own[5] = reverse ? 2 : 1; p->id.peer[5] = reverse ? 1 : 2;
    memcpy(p->id.ssid, "offline-6ghz", 12); p->id.ssid_len = 12;
    p->id.frequency_mhz = 6135; p->owner = reverse ? 202 : 101; p->now = 100;
    nfa_auth_broker_init(&p->b, 1);
    CHECK(!nfa_auth_broker_claim(&p->b, p->owner));
    CHECK(!nfa_auth_worker_init(&p->w, p, tx, complete));
}
static void begin(struct endpoint *p, const char *pw)
{
    uint8_t secret[128] = {0}; size_t len = strlen(pw); memcpy(secret, pw, len);
    CHECK(!nfa_auth_broker_begin(&p->b, &p->id, secret, len, p->now, &p->generation));
    CHECK(p->generation && zero(secret, sizeof(secret)));
}
static int next(struct endpoint *p)
{
    struct nfa_auth_event e;
    CHECK(!nfa_auth_broker_next(&p->b, p->owner, p->now, &e));
    int rc = nfa_auth_worker_event(&p->w, &e, p->now);
    CHECK(zero(&e, sizeof(e))); return rc;
}
static int take_and_complete(struct endpoint *p, struct nfa_auth_tx *t)
{
    uint32_t ticket=0;
    int rc=nfa_auth_broker_take_tx(&p->b,p->generation,p->now,t,&ticket);
    if (rc) return rc;
    CHECK(ticket);
    return nfa_auth_broker_tx_status(&p->b,p->generation,ticket,1,p->now);
}
static void transfer_pair(struct endpoint *a, struct endpoint *b)
{
    struct nfa_auth_tx at, bt;
    CHECK(!take_and_complete(a,&at));
    CHECK(!take_and_complete(b,&bt));
    CHECK(!nfa_auth_broker_rx(&b->b, b->generation, at.frequency_mhz,
        b->id.own, a->id.own, b->id.peer, at.body, at.body_len, b->now));
    CHECK(!nfa_auth_broker_rx(&a->b, a->generation, bt.frequency_mhz,
        a->id.own, b->id.own, a->id.peer, bt.body, bt.body_len, a->now));
    nfa_auth_wipe(&at, sizeof(at)); nfa_auth_wipe(&bt, sizeof(bt));
}
static void destroy(struct endpoint *p)
{
    nfa_auth_worker_destroy(&p->w); CHECK(zero(&p->w, sizeof(p->w)));
    nfa_auth_broker_stop(&p->b);
    CHECK(!p->b.enabled && !p->b.owner && !p->b.count && p->b.phase == NFA_AUTH_IDLE);
    CHECK(zero(p->b.queue, sizeof(p->b.queue)) && zero(&p->b.tx, sizeof(p->b.tx)) &&
        zero(&p->b.result, sizeof(p->b.result)) && zero(&p->b.flight, sizeof(p->b.flight)) && zero(&p->b.identity, sizeof(p->b.identity)));
}
static void exchange(int mismatch, int tamper)
{
    struct endpoint *a = calloc(1, sizeof(*a)), *b = calloc(1, sizeof(*b));
    CHECK(a && b); init(a, 0); init(b, 1);
    begin(a, password); begin(b, mismatch ? "incorrect-offline-secret" : password);
    CHECK(!next(a) && !next(b));
    transfer_pair(a,b); CHECK(!next(a) && !next(b));
    if (tamper) b->b.tx.body[20] ^= 1;
    transfer_pair(a,b);
    int ar = next(a), br = next(b);
    struct nfa_auth_result ak, bk;
    if (mismatch || tamper) {
        CHECK(ar < 0 && a->failed == 1 && a->completed == 0);
        CHECK(nfa_auth_broker_take_result(&a->b,a->generation,&a->id,a->now,&ak) != NFA_AUTH_OK);
        CHECK(zero(&ak,sizeof(ak)));
        if (mismatch) CHECK(br < 0 && b->failed == 1);
    } else {
        CHECK(!ar && !br && a->completed == 1 && b->completed == 1);
        CHECK(a->b.phase == NFA_AUTH_DONE && !a->w.session && !b->w.session);
        struct nfa_auth_identity wrong = a->id; ++wrong.frequency_mhz;
        CHECK(nfa_auth_broker_take_result(&a->b,a->generation,&wrong,a->now,&ak) == NFA_AUTH_BAD_ARGUMENT);
        CHECK(zero(&ak,sizeof(ak)) && a->b.phase == NFA_AUTH_DONE);
        CHECK(!nfa_auth_broker_take_result(&a->b,a->generation,&a->id,a->now,&ak));
        CHECK(!nfa_auth_broker_take_result(&b->b,b->generation,&b->id,b->now,&bk));
        CHECK(!zero(ak.pmk,32) && !memcmp(ak.pmk,bk.pmk,32) && !memcmp(ak.pmkid,bk.pmkid,16));
        CHECK(zero(&a->b.result,sizeof(a->b.result)) && !a->b.count);
        CHECK(nfa_auth_broker_take_result(&a->b,a->generation,&a->id,a->now,&ak) == NFA_AUTH_STALE);
        CHECK(zero(&ak,sizeof(ak)));
    }
    nfa_auth_wipe(&ak,sizeof(ak)); nfa_auth_wipe(&bk,sizeof(bk));
    destroy(a); destroy(b); free(a); free(b);
}
static void lifecycle(void)
{
    struct endpoint *p = calloc(1, sizeof(*p)); CHECK(p); init(p,0);
    struct nfa_auth_event e; struct nfa_auth_status s;
    CHECK(nfa_auth_broker_claim(&p->b,0)==NFA_AUTH_BAD_ARGUMENT);
    CHECK(nfa_auth_broker_claim(&p->b,900)==NFA_AUTH_BUSY);
    CHECK(!nfa_auth_broker_claim(&p->b,p->owner));
    begin(p,password);
    CHECK(nfa_auth_broker_next(&p->b,900,999999,&e)==NFA_AUTH_NOT_OWNER && zero(&e,sizeof(e)));
    CHECK(p->b.phase==NFA_AUTH_PENDING); /* wrong owner cannot trigger timeout */
    nfa_auth_broker_release(&p->b,900); CHECK(p->b.owner==p->owner);
    CHECK(!next(p));
    struct nfa_sae_session *live=p->w.session;
    CHECK(nfa_auth_worker_init(&p->w,p,tx,complete)<0&&p->w.session==live);
    struct nfa_auth_tx old;
    CHECK(!take_and_complete(p,&old));
    uint64_t previous=p->generation;
    for (unsigned reason=NFA_AUTH_REASON_LEAVE; reason<=NFA_AUTH_REASON_STOP; ++reason) {
        nfa_auth_broker_cancel(&p->b,reason);
        CHECK(p->b.phase==NFA_AUTH_IDLE && zero(&p->b.tx,sizeof(p->b.tx)));
        CHECK(zero(&p->b.identity,sizeof(p->b.identity)) && zero(&p->b.result,sizeof(p->b.result)));
        CHECK(!nfa_auth_broker_next(&p->b,p->owner,p->now,&e));
        CHECK(e.kind==NFA_AUTH_CANCEL && e.reason==reason && !e.password_len && !e.body_len);
        CHECK(!nfa_auth_worker_event(&p->w,&e,p->now) && !p->w.session && zero(&e,sizeof(e)));
        begin(p,password); CHECK(p->generation>previous); previous=p->generation;
        CHECK(nfa_auth_broker_tx(&p->b,p->owner,&old,999999)==NFA_AUTH_STALE);
        CHECK(p->b.phase==NFA_AUTH_PENDING); CHECK(!next(p));
    }
    nfa_auth_broker_release(&p->b,p->owner);
    CHECK(!p->b.owner && zero(p->b.queue,sizeof(p->b.queue)) && !p->b.tx_pending);
    CHECK(!nfa_auth_broker_claim(&p->b,900)); p->owner=900;
    begin(p,password); CHECK(!next(p));
    nfa_auth_broker_status(&p->b,p->now+5000,&s);
    CHECK(s.reason==NFA_AUTH_REASON_TIMEOUT && s.phase==NFA_AUTH_IDLE);
    CHECK(!nfa_auth_broker_next(&p->b,p->owner,p->now+5000,&e) && e.kind==NFA_AUTH_CANCEL);
    CHECK(!nfa_auth_worker_event(&p->w,&e,p->now+5000) && !p->w.session);
    p->now+=6000; begin(p,password);
    nfa_auth_broker_status(&p->b,p->now-1,&s);
    CHECK(s.reason==NFA_AUTH_REASON_CLOCK && s.phase==NFA_AUTH_IDLE);
    CHECK(!nfa_auth_broker_next(&p->b,p->owner,p->now,&e) && e.kind==NFA_AUTH_CANCEL);
    CHECK(zero(e.password,sizeof(e.password)) && zero(e.body,sizeof(e.body)));
    nfa_auth_wipe(&e,sizeof(e));
    begin(p,password); CHECK(!next(p));
    struct nfa_auth_event duplicate={0};
    duplicate.version=NFA_AUTH_VERSION;duplicate.size=sizeof(duplicate);duplicate.kind=NFA_AUTH_START;
    duplicate.generation=p->generation-1;duplicate.event_id=1;duplicate.password_len=5;
    memset(duplicate.password,0xa5,sizeof(duplicate.password));
    CHECK(!nfa_auth_worker_event(&p->w,&duplicate,p->now) && p->w.session && zero(&duplicate,sizeof(duplicate)));
    /* Worker independently expires the session even without an RX event. */
    p->now+=5000;CHECK(nfa_auth_worker_tick(&p->w,p->now)<0 && !p->w.session);
    nfa_auth_broker_cancel(&p->b,NFA_AUTH_REASON_LEAVE);
    p->b.generation=UINT64_MAX;
    uint8_t pw[128]={1};uint64_t gen=1;
    CHECK(nfa_auth_broker_begin(&p->b,&p->id,pw,sizeof(pw),p->now,&gen)==NFA_AUTH_BAD_ARGUMENT && !gen);
    CHECK(zero(pw,sizeof(pw)));
    destroy(p); free(p);
}
static void early_confirm(int fail_status)
{
    struct endpoint *a=calloc(1,sizeof(*a)),*b=calloc(1,sizeof(*b));CHECK(a&&b);
    init(a,0);init(b,1);begin(a,password);begin(b,password);CHECK(!next(a)&&!next(b));
    transfer_pair(a,b);CHECK(!next(a)&&!next(b));
    struct nfa_auth_tx bt,at;
    CHECK(!take_and_complete(b,&bt));
    CHECK(a->b.tx_pending&&!a->b.confirm_sent);
    CHECK(!nfa_auth_broker_rx(&a->b,a->generation,6135,a->id.own,a->id.peer,a->id.peer,bt.body,bt.body_len,a->now));
    CHECK(!next(a)&&a->completed==1&&!a->w.session&&a->b.phase==NFA_AUTH_WAIT_TX);
    struct nfa_auth_result result;
    CHECK(nfa_auth_broker_take_result(&a->b,a->generation,&a->id,a->now,&result)==NFA_AUTH_AGAIN&&zero(&result,sizeof(result)));
    uint32_t ticket=0;
    CHECK(!nfa_auth_broker_take_tx(&a->b,a->generation,a->now,&at,&ticket)&&ticket&&a->b.phase==NFA_AUTH_WAIT_TX);
    CHECK(nfa_auth_broker_take_result(&a->b,a->generation,&a->id,a->now,&result)==NFA_AUTH_AGAIN&&zero(&result,sizeof(result)));
    CHECK(nfa_auth_broker_tx_status(&a->b,a->generation,ticket+1,1,999999)==NFA_AUTH_STALE&&a->b.phase==NFA_AUTH_WAIT_TX);
    CHECK(!nfa_auth_broker_tx_status(&a->b,a->generation,ticket,!fail_status,a->now));
    if(fail_status){
        CHECK(a->b.phase==NFA_AUTH_IDLE&&a->b.reason==NFA_AUTH_REASON_TX_FAILED&&zero(&a->b.result,sizeof(a->b.result)));
        CHECK(nfa_auth_broker_take_result(&a->b,a->generation,&a->id,a->now,&result)==NFA_AUTH_STALE&&zero(&result,sizeof(result)));
        uint64_t previous=a->generation;begin(a,password);CHECK(!next(a));
        CHECK(nfa_auth_broker_tx_status(&a->b,previous,ticket,1,999999)==NFA_AUTH_STALE&&a->b.phase==NFA_AUTH_ACTIVE);
        destroy(a);destroy(b);free(a);free(b);return;
    }
    CHECK(a->b.phase==NFA_AUTH_DONE&&a->b.completed==1);
    CHECK(nfa_auth_broker_tx_status(&a->b,a->generation,ticket,1,999999)==NFA_AUTH_STALE&&a->b.phase==NFA_AUTH_DONE);
    CHECK(!nfa_auth_broker_rx(&b->b,b->generation,6135,b->id.own,b->id.peer,b->id.peer,at.body,at.body_len,b->now));
    CHECK(!next(b)&&b->completed==1);
    CHECK(!nfa_auth_broker_take_result(&a->b,a->generation,&a->id,a->now,&result));
    nfa_auth_wipe(&result,sizeof(result));
    destroy(a);destroy(b);free(a);free(b);
}
static void queue_and_validation(void)
{
    struct endpoint *p=calloc(1,sizeof(*p));CHECK(p);init(p,0);
    struct nfa_auth_tx t;struct nfa_auth_event e;
    begin(p,password);CHECK(!next(p));
    CHECK(!take_and_complete(p,&t));
    struct nfa_auth_completion c={0};c.version=NFA_AUTH_VERSION;c.size=sizeof(c);c.generation=p->generation;c.success=1;
    CHECK(nfa_auth_broker_complete(&p->b,p->owner,&c,p->now)==NFA_AUTH_BAD_ARGUMENT); /* no peer Confirm */
    CHECK(nfa_auth_broker_tx(&p->b,999,&t,99999)==NFA_AUTH_NOT_OWNER);
    struct nfa_auth_tx bad=t;bad.body_len=513;
    CHECK(nfa_auth_broker_tx(&p->b,p->owner,&bad,p->now)==NFA_AUTH_BAD_ARGUMENT);
    bad=t;bad.frequency_mhz=2412;
    CHECK(nfa_auth_broker_tx(&p->b,p->owner,&bad,p->now)==NFA_AUTH_BAD_ARGUMENT);
    bad=t;bad.body[4]=0;
    CHECK(nfa_auth_broker_tx(&p->b,p->owner,&bad,p->now)==NFA_AUTH_BAD_ARGUMENT); /* H2E downgrade */
    bad=t;bad.reserved=1;
    CHECK(nfa_auth_broker_tx(&p->b,p->owner,&bad,p->now)==NFA_AUTH_BAD_ARGUMENT);
    uint8_t wrong[6]={2,0,0,0,0,9};
    CHECK(nfa_auth_broker_rx(&p->b,p->generation,6135,p->id.own,wrong,p->id.peer,t.body,t.body_len,99999)==NFA_AUTH_BAD_ARGUMENT);
    CHECK(p->b.phase==NFA_AUTH_ACTIVE);
    for(unsigned i=0;i<NFA_AUTH_QUEUE;++i)
        CHECK(!nfa_auth_broker_rx(&p->b,p->generation,6135,p->id.own,p->id.peer,p->id.peer,t.body,t.body_len,p->now));
    CHECK(nfa_auth_broker_rx(&p->b,p->generation,6135,p->id.own,p->id.peer,p->id.peer,t.body,t.body_len,p->now)==NFA_AUTH_BUSY);
    CHECK(p->b.phase==NFA_AUTH_IDLE && p->b.overflow==1 && p->b.count==1);
    CHECK(!nfa_auth_broker_next(&p->b,p->owner,p->now,&e) && e.kind==NFA_AUTH_CANCEL);
    CHECK(zero(e.password,sizeof(e.password)) && zero(e.body,sizeof(e.body)));
    CHECK(!nfa_auth_worker_event(&p->w,&e,p->now));
    p->fail_tx=1; begin(p,password);CHECK(next(p)<0 && !p->w.session && p->failed==1);
    p->fail_tx=0;
    /* Bounded retry path consumes at most the fixed mailbox budget. */
    begin(p,password); CHECK(!next(p));
    CHECK(!take_and_complete(p,&t));
    for(unsigned i=0;i<3;++i) {
        p->now+=500;CHECK(!nfa_auth_worker_tick(&p->w,p->now));
        CHECK(!take_and_complete(p,&t));
    }
    p->now+=500;CHECK(nfa_auth_worker_tick(&p->w,p->now)<0 && !p->w.session);
    /* Invalid START never reaches the ECC engine and is fully erased. */
    memset(&e,0,sizeof(e));e.version=NFA_AUTH_VERSION;e.size=sizeof(e);e.kind=NFA_AUTH_START;
    e.generation=p->generation+1;e.event_id=1;e.deadline_ms=p->now+5000;e.identity=p->id;e.password_len=129;
    memset(e.password,0xa5,sizeof(e.password));
    CHECK(nfa_auth_worker_event(&p->w,&e,p->now)<0 && zero(&e,sizeof(e)) && !p->w.session);
    nfa_auth_broker_stop(&p->b);
    uint8_t secret[128]={1};uint64_t gen=1;
    CHECK(nfa_auth_broker_begin(&p->b,&p->id,secret,128,p->now,&gen)==NFA_AUTH_DISABLED && !gen && zero(secret,128));
    CHECK(nfa_auth_broker_claim(&p->b,123)==NFA_AUTH_DISABLED);
    destroy(p);free(p);
}
static void delayed_commit_status(void)
{
    struct endpoint *a=calloc(1,sizeof(*a)),*b=calloc(1,sizeof(*b));CHECK(a&&b);
    init(a,0);init(b,1);begin(a,password);begin(b,password);CHECK(!next(a)&&!next(b));
    struct nfa_auth_tx ac,bc,af,bf,none;uint32_t first=0,last=0;
    CHECK(!nfa_auth_broker_take_tx(&a->b,a->generation,a->now,&ac,&first)&&first);
    CHECK(!take_and_complete(b,&bc));
    CHECK(!nfa_auth_broker_rx(&a->b,a->generation,6135,a->id.own,a->id.peer,a->id.peer,bc.body,bc.body_len,a->now));
    CHECK(!nfa_auth_broker_rx(&b->b,b->generation,6135,b->id.own,b->id.peer,b->id.peer,ac.body,ac.body_len,b->now));
    CHECK(!next(a)&&!next(b));CHECK(a->b.tx_inflight&&a->b.tx_pending&&!a->b.commit_sent);
    CHECK(!take_and_complete(b,&bf));
    CHECK(!nfa_auth_broker_rx(&a->b,a->generation,6135,a->id.own,a->id.peer,a->id.peer,bf.body,bf.body_len,a->now));
    CHECK(!next(a)&&a->b.phase==NFA_AUTH_WAIT_TX);
    CHECK(nfa_auth_broker_take_tx(&a->b,a->generation,a->now,&none,&last)==NFA_AUTH_BUSY&&!last&&zero(&none,sizeof(none)));
    CHECK(!nfa_auth_broker_tx_status(&a->b,a->generation,first,1,a->now)&&a->b.phase==NFA_AUTH_WAIT_TX);
    CHECK(!nfa_auth_broker_take_tx(&a->b,a->generation,a->now,&af,&last)&&last>first);
    CHECK(nfa_auth_broker_tx_status(&a->b,a->generation,first,1,999999)==NFA_AUTH_STALE&&a->b.phase==NFA_AUTH_WAIT_TX);
    CHECK(!nfa_auth_broker_tx_status(&a->b,a->generation,last,1,a->now)&&a->b.phase==NFA_AUTH_DONE);
    CHECK(!nfa_auth_broker_rx(&b->b,b->generation,6135,b->id.own,b->id.peer,b->id.peer,af.body,af.body_len,b->now));
    CHECK(!next(b)&&b->b.phase==NFA_AUTH_DONE);
    struct nfa_auth_result ak,bk;
    CHECK(!nfa_auth_broker_take_result(&a->b,a->generation,&a->id,a->now,&ak));
    CHECK(!nfa_auth_broker_take_result(&b->b,b->generation,&b->id,b->now,&bk));
    CHECK(!memcmp(ak.pmk,bk.pmk,32)&&!memcmp(ak.pmkid,bk.pmkid,16));
    nfa_auth_wipe(&ak,sizeof(ak));nfa_auth_wipe(&bk,sizeof(bk));
    destroy(a);destroy(b);free(a);free(b);
}
static void management_boundary(void)
{
    struct endpoint *p=calloc(1,sizeof(*p));CHECK(p);init(p,0);begin(p,password);CHECK(!next(p));
    struct nfa_auth_tx t;struct nfa_auth_mpdu m;
    CHECK(!take_and_complete(p,&t));
    CHECK(!nfa_auth_mgmt_build(&p->id,&t,0xabc,&m)&&m.len==128);
    CHECK(m.bytes[0]==0xb0&&!m.bytes[1]&&m.bytes[22]==0xc0&&m.bytes[23]==0xab);
    CHECK(!memcmp(m.bytes+4,p->id.peer,6)&&!memcmp(m.bytes+10,p->id.own,6)&&!memcmp(m.bytes+16,p->id.peer,6));
    CHECK(!memcmp(m.bytes+24,t.body,t.body_len));
    struct nfa_auth_mpdu valid=m;
    CHECK(nfa_auth_mgmt_build(&p->id,&t,4096,&m)==NFA_AUTH_BAD_ARGUMENT&&zero(&m,sizeof(m)));
    struct nfa_auth_tx bad=t;bad.body_len=513;
    CHECK(nfa_auth_mgmt_build(&p->id,&bad,1,&m)==NFA_AUTH_BAD_ARGUMENT&&zero(&m,sizeof(m)));
    bad=t;bad.body[4]=0;CHECK(nfa_auth_mgmt_build(&p->id,&bad,1,&m)==NFA_AUTH_BAD_ARGUMENT);
    /* Simulate AP->STA addressing, retaining a well-formed SAE body. */
    m=valid;memcpy(m.bytes+4,p->id.own,6);memcpy(m.bytes+10,p->id.peer,6);
    valid=m;
    CHECK(!nfa_auth_broker_rx_mpdu(&p->b,p->generation,6135,m.bytes,m.len,p->now));
    struct nfa_auth_event e;
    CHECK(!nfa_auth_broker_next(&p->b,p->owner,p->now,&e)&&e.kind==NFA_AUTH_RX&&e.body_len==104);
    nfa_auth_wipe(&e,sizeof(e));
    for(unsigned flag=0;flag<8;++flag){
        m=valid;m.bytes[1]=(uint8_t)(1U<<flag);
        int rc=nfa_auth_broker_rx_mpdu(&p->b,p->generation,6135,m.bytes,m.len,p->now);
        if(flag>=3&&flag<=5){CHECK(!rc);CHECK(!nfa_auth_broker_next(&p->b,p->owner,p->now,&e));nfa_auth_wipe(&e,sizeof(e));}
        else CHECK(rc==NFA_AUTH_BAD_ARGUMENT);
    }
    m=valid;m.bytes[22]|=1;CHECK(nfa_auth_broker_rx_mpdu(&p->b,p->generation,6135,m.bytes,m.len,p->now)==NFA_AUTH_BAD_ARGUMENT);
    CHECK(nfa_auth_broker_rx_mpdu(&p->b,p->generation,2412,valid.bytes,valid.len,99999)==NFA_AUTH_BAD_ARGUMENT&&p->b.phase==NFA_AUTH_ACTIVE);
    CHECK(nfa_auth_broker_rx_mpdu(&p->b,p->generation,6135,NULL,0,p->now)==NFA_AUTH_BAD_ARGUMENT);
    for(size_t len=0;len<30;++len)CHECK(nfa_auth_broker_rx_mpdu(&p->b,p->generation,6135,valid.bytes,len,p->now)==NFA_AUTH_BAD_ARGUMENT);
    /* Random malformed headers/payload lengths, with queue draining/reset. */
    uint32_t seed=765;uint8_t fuzz[24+NFA_AUTH_MAX_BODY+1];
    for(unsigned i=0;i<20000;++i){
        seed=seed*1664525U+1013904223U;size_t len=seed%sizeof(fuzz);
        for(size_t j=0;j<len;++j){seed=seed*1664525U+1013904223U;fuzz[j]=(uint8_t)(seed>>24);}
        int rc=nfa_auth_broker_rx_mpdu(&p->b,p->generation,6135,fuzz,len,p->now);
        CHECK(rc==NFA_AUTH_BAD_ARGUMENT); /* unrelated addresses/algorithm */
    }
    destroy(p);free(p);
}
int main(void)
{
    for(unsigned i=0;i<20;++i) exchange(0,0);
    exchange(1,0);exchange(0,1);early_confirm(0);early_confirm(1);delayed_commit_status();lifecycle();queue_and_validation();management_boundary();
    printf("SAE transport/worker: %u checks, 0 failures (no radio)\n",checks);
    return 0;
}
