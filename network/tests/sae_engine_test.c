/* Real H2E/Commit/Confirm exchange and hostile input; no radio. */
#include "../auth/nfa_sae.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static unsigned checks;
#define CHECK(expr) do { ++checks; assert(expr); } while (0)
static const uint8_t a[6] = {2,0,0,0,0,1}, b[6] = {2,0,0,0,0,2};
static int zero(const void *buf, size_t len)
{
    const uint8_t *p = buf;
    for (size_t i = 0; i < len; ++i) if (p[i]) return 0;
    return 1;
}
static struct nfa_sae_session *start(const uint8_t *own, const uint8_t *peer,
    const char *pw, struct nfa_sae_frame *out)
{
    struct nfa_sae_config cfg = {0};
    memcpy(cfg.own, own, 6); memcpy(cfg.peer, peer, 6);
    memcpy(cfg.ssid, "nfa-sae-offline", 15); cfg.ssid_len = 15;
    cfg.generation = 765;
    uint8_t secret[128] = {0}; size_t len = strlen(pw);
    memcpy(secret, pw, len);
    struct nfa_sae_session *s = NULL;
    CHECK(nfa_sae_start(&cfg, secret, len, 100, &s, out) == NFA_SAE_SEND);
    CHECK(zero(secret, sizeof(secret)));
    CHECK(out->len == 104 && out->body[0] == 3 && out->body[2] == 1 &&
        out->body[4] == 126 && out->body[6] == 19);
    return s;
}
static void exchange(int mismatch, int tamper, int retries)
{
    struct nfa_sae_frame ac, bc, af, bf, out;
    struct nfa_sae_session *sa = start(a, b, "offline-secret-one", &ac);
    struct nfa_sae_session *sb = start(b, a,
        mismatch ? "offline-secret-two" : "offline-secret-one", &bc);
    struct nfa_sae_keys ka, kb;
    memset(&ka, 0xa5, sizeof(ka));
    CHECK(nfa_sae_take_keys(sa,765,101,&ka) == NFA_SAE_ERROR && zero(&ka,sizeof(ka)));
    CHECK(nfa_sae_receive(sa,764,b,bc.body,bc.len,101,&out) == NFA_SAE_IGNORE);
    CHECK(nfa_sae_receive(sa,765,a,bc.body,bc.len,101,&out) == NFA_SAE_IGNORE);
    CHECK(nfa_sae_receive(sa,765,b,ac.body,ac.len,102,&out) == NFA_SAE_IGNORE); // reflection
    CHECK(nfa_sae_receive(sa,765,b,bc.body,bc.len,103,&af) == NFA_SAE_SEND);
    CHECK(nfa_sae_receive(sb,765,a,ac.body,ac.len,103,&bf) == NFA_SAE_SEND);
    CHECK(af.len == 40 && bf.len == 40 && af.body[2] == 2 && !af.body[4]);
    if (retries) {
        CHECK(nfa_sae_receive(sa,765,b,bc.body,bc.len,104,&out) == NFA_SAE_IGNORE);
        CHECK(nfa_sae_receive(sa,765,b,bc.body,bc.len,603,&out) == NFA_SAE_SEND);
        CHECK(out.len == af.len && !memcmp(out.body,af.body,af.len));
    }
    if (tamper) bf.body[17] ^= 1;
    int ra = nfa_sae_receive(sa,765,b,bf.body,bf.len,700,&out);
    int rb = nfa_sae_receive(sb,765,a,af.body,af.len,700,&out);
    if (mismatch || tamper) {
        CHECK(ra == NFA_SAE_ERROR);
        CHECK(nfa_sae_take_keys(sa,765,701,&ka) == NFA_SAE_ERROR && zero(&ka,sizeof(ka)));
        if (mismatch) CHECK(rb == NFA_SAE_ERROR);
    } else {
        CHECK(ra == NFA_SAE_ACCEPTED && rb == NFA_SAE_ACCEPTED);
        CHECK(nfa_sae_take_keys(sa,764,701,&ka) == NFA_SAE_ERROR && zero(&ka,sizeof(ka)));
        CHECK(nfa_sae_take_keys(sa,765,701,&ka) == NFA_SAE_ACCEPTED);
        CHECK(nfa_sae_take_keys(sb,765,701,&kb) == NFA_SAE_ACCEPTED);
        CHECK(!zero(ka.pmk,32) && !memcmp(ka.pmk,kb.pmk,32) && !memcmp(ka.pmkid,kb.pmkid,16));
        CHECK(nfa_sae_take_keys(sa,765,702,&ka) == NFA_SAE_ERROR && zero(&ka,sizeof(ka)));
        CHECK(nfa_sae_receive(sa,765,b,bf.body,bf.len,703,&out) == NFA_SAE_ERROR);
    }
    nfa_sae_destroy(sa); nfa_sae_destroy(sb);
}
int main(void)
{
    for (unsigned i=0;i<50;++i) exchange(0,0,i%2);
    exchange(1,0,0); exchange(0,1,0);
    struct nfa_sae_frame first, out;
    struct nfa_sae_session *s = start(a,b,"timeout-password",&first);
    CHECK(nfa_sae_retry(s,765,599,&out) == NFA_SAE_IGNORE);
    for (unsigned i=0;i<3;++i) {
        CHECK(nfa_sae_retry(s,765,600+i*500,&out) == NFA_SAE_SEND);
        CHECK(out.len==first.len && !memcmp(out.body,first.body,first.len));
    }
    CHECK(nfa_sae_retry(s,765,2100,&out) == NFA_SAE_ERROR);
    nfa_sae_destroy(s);
    s=start(a,b,"timeout-password",&first);
    CHECK(nfa_sae_retry(s,765,5100,&out)==NFA_SAE_ERROR); nfa_sae_destroy(s);
    s=start(a,b,"timeout-password",&first);
    CHECK(nfa_sae_retry(s,765,99,&out)==NFA_SAE_ERROR); nfa_sae_destroy(s);
    s=start(a,b,"token-password",&first);
    uint8_t token[]={3,0,1,0,76,0,19,0,255,4,93,0xaa,0xbb,0xcc};
    CHECK(nfa_sae_receive(s,765,b,token,sizeof(token),110,&out)==NFA_SAE_SEND);
    CHECK(out.len==first.len+6 && !memcmp(out.body,first.body,first.len));
    CHECK(!memcmp(out.body+first.len,token+8,6));
    for(unsigned i=0;i<2;++i) CHECK(nfa_sae_receive(s,765,b,token,sizeof(token),120+i,&out)==NFA_SAE_SEND);
    CHECK(nfa_sae_receive(s,765,b,token,sizeof(token),130,&out)==NFA_SAE_ERROR);
    nfa_sae_destroy(s);
    s=start(a,b,"h2e-required",&first);first.body[4]=0;
    CHECK(nfa_sae_receive(s,765,b,first.body,first.len,110,&out)==NFA_SAE_ERROR);
    nfa_sae_destroy(s);
    s=start(a,b,"invalid-element",&first);
    memset(first.body+8,0,first.len-8);
    CHECK(nfa_sae_receive(s,765,b,first.body,first.len,110,&out)==NFA_SAE_ERROR);
    nfa_sae_destroy(s);
    // Untrusted short/oversized inputs must not be dereferenced or authorize.
    for(size_t len=0;len<8;++len) {
        s=start(a,b,"short-message",&first);
        (void)nfa_sae_receive(s,765,b,first.body,len,110,&out);
        struct nfa_sae_keys keys;
        CHECK(nfa_sae_take_keys(s,765,111,&keys)==NFA_SAE_ERROR && zero(&keys,sizeof(keys)));
        nfa_sae_destroy(s);
    }
    s=start(a,b,"long-input",&first);
    uint8_t single=3;
    CHECK(nfa_sae_receive(s,765,b,&single,NFA_SAE_MAX_BODY+1,110,&out)==NFA_SAE_IGNORE);
    nfa_sae_destroy(s);
    // Fuzz hostile Commit payloads with the real hostap parser. None may
    // yield keys without a separately verified peer Confirm.
    unsigned random_state=765066;
    for(unsigned i=0;i<200;++i) {
        s=start(a,b,"malformed-commit",&first);
        uint8_t bytes[NFA_SAE_MAX_BODY];
        for(size_t j=0;j<sizeof(bytes);++j) {
            random_state=random_state*1664525U+1013904223U;
            bytes[j]=(uint8_t)(random_state>>24);
        }
        size_t len=8+i%200;
        bytes[0]=3;bytes[1]=0;bytes[2]=1;bytes[3]=0;bytes[4]=126;bytes[5]=0;
        bytes[6]=19;bytes[7]=0;
        (void)nfa_sae_receive(s,765,b,bytes,len,110,&out);
        struct nfa_sae_keys keys;
        CHECK(nfa_sae_take_keys(s,765,111,&keys)==NFA_SAE_ERROR && zero(&keys,sizeof(keys)));
        nfa_sae_destroy(s);
    }
    struct nfa_sae_config bad={0}; struct nfa_sae_session *owner=NULL;
    uint8_t password[129];memset(password,0x5a,sizeof(password));
    CHECK(nfa_sae_start(&bad,password,sizeof(password),0,&owner,&out)==NFA_SAE_ERROR);
    CHECK(!owner && zero(password,sizeof(password)));
    nfa_sae_destroy(NULL);
    printf("SAE H2E engine: %u checks, 0 failures (offline; no radio)\n",checks);
}
