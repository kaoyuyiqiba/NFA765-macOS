#include "../airport/SaeJoin.hpp"
#include "../airport/CardSecurityCapabilities.hpp"
#include "../airport/abi/Airport/apple80211_ioctl.h"
#include <cassert>
#include <cstdio>
#include <random>
static void put32(uint8_t *p, uint32_t n) {
    for(unsigned i=0;i<4;++i) p[i]=uint8_t(n>>(8*i));
}
int main() {
    // Exercise the production bit encoder with the actual Sequoia ABI.
    apple80211_capability_data caps={};
    NfaCardSecurity::apply(caps.capabilities,false);
    for(auto b:caps.capabilities)assert(b==0);
    caps.capabilities[0]=0x44;
    NfaCardSecurity::apply(caps.capabilities,true);
    for(size_t i=0;i<sizeof(caps.capabilities);++i)
        assert(caps.capabilities[i]==(i==0 ? 0x44 : i==6 ? 0x10 : i==9 || i==12 ? 0x08 : 0));
    const uint8_t rsn[]={48,26,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,8,
        0xc0,0,0,0,0,15,172,6};
    uint8_t ies[1536]={};memcpy(ies,rsn,sizeof(rsn));
    ies[sizeof(rsn)]=244;ies[sizeof(rsn)+1]=1;ies[sizeof(rsn)+2]=0x20;
    assert(nfa_sae_6ghz_policy(ies,sizeof(rsn)+3)==NFA_SAE_POLICY_OK);
    assert(nfa_sae_rsn_policy(rsn,sizeof(rsn))==NFA_SAE_POLICY_OK);
    assert(nfa_sae_6ghz_policy(ies,sizeof(rsn))==NFA_SAE_POLICY_H2E_REQUIRED);
    ies[sizeof(rsn)+2]=0;assert(nfa_sae_6ghz_policy(ies,sizeof(rsn)+3)==NFA_SAE_POLICY_H2E_REQUIRED);
    ies[sizeof(rsn)+2]=0x21;assert(nfa_sae_6ghz_policy(ies,sizeof(rsn)+3)==NFA_SAE_POLICY_MALFORMED);
    ies[sizeof(rsn)+2]=0x20;
    for(size_t n=0;n<sizeof(rsn);++n) assert(nfa_sae_rsn_policy(rsn,n)!=NFA_SAE_POLICY_OK);
    uint8_t bad[sizeof(rsn)];memcpy(bad,rsn,sizeof(rsn));bad[19]=2;
    assert(nfa_sae_rsn_policy(bad,sizeof(bad))==NFA_SAE_POLICY_UNSUPPORTED_AKM);
    memcpy(bad,rsn,sizeof(rsn));bad[20]=0x80;
    assert(nfa_sae_rsn_policy(bad,sizeof(bad))==NFA_SAE_POLICY_PMF_REQUIRED);
    memcpy(bad,rsn,sizeof(rsn));bad[7]=2;
    assert(nfa_sae_rsn_policy(bad,sizeof(bad))==NFA_SAE_POLICY_UNSUPPORTED_CIPHER);
    memcpy(bad,rsn,sizeof(rsn));bad[8]=255;bad[9]=255;
    assert(nfa_sae_rsn_policy(bad,sizeof(bad))==NFA_SAE_POLICY_MALFORMED);
    memcpy(ies+sizeof(rsn)+3,rsn,sizeof(rsn));
    assert(nfa_sae_6ghz_policy(ies,2*sizeof(rsn)+3)==NFA_SAE_POLICY_MALFORMED);
    uint8_t wire[0x2cc]={};put32(wire+0x10,1);put32(wire+0x14,1U<<12);
    put32(wire+0x1c,8);memcpy(wire+0x20,"test-6gh",8);
    put32(wire+0x44,9);put32(wire+0x48,10);memcpy(wire+0x50,"test-only",9);
    wire[0xd4]=sizeof(rsn);memcpy(wire+0xd6,rsn,sizeof(rsn));
    put32(wire+0x214,1);wire[0x21c]=2;wire[0x221]=1;wire[0x228]=37;wire[0x229]=0x50;
    AirportWCL::JoinRequest decoded={};QwzSaeJoin::Request candidate={};qwzmac_native_join legacy={};
    assert(AirportWCL::decodeJoin(wire,sizeof(wire),decoded));
    assert(QwzSaeJoin::translate(decoded,candidate));
    assert(candidate.passwordLength==9 && !memcmp(candidate.password,"test-only",9));
    assert(!QwzJoin::translate(decoded,legacy)); // no unsafe enable of legacy connection path
    for(uint32_t cipher:{6U,7U,9U}) {
        decoded.keyCipher=cipher;assert(!QwzSaeJoin::translate(decoded,candidate));
        for(auto byte:candidate.password)assert(!byte);
    }
    decoded.keyCipher=10;decoded.upperAuth=8;assert(!QwzSaeJoin::translate(decoded,candidate));
    decoded.upperAuth=1U<<12;decoded.channelSpec=0xd025;assert(!QwzSaeJoin::translate(decoded,candidate));
    decoded.channelSpec=0x5025;decoded.keyLength=33;assert(!QwzSaeJoin::translate(decoded,candidate));
    put32(wire+0x44,33);assert(!AirportWCL::decodeJoin(wire,sizeof(wire),decoded));
    put32(wire+0x44,32);assert(AirportWCL::decodeJoin(wire,sizeof(wire),decoded));
    assert(QwzSaeJoin::translate(decoded,candidate));QwzJoin::wipe(&candidate,sizeof(candidate));
    for(auto byte:candidate.password)assert(!byte);
    std::mt19937 rng(765066);
    for(unsigned i=0;i<30000;++i) {
        size_t n=rng()%sizeof(ies);for(size_t j=0;j<n;++j)ies[j]=uint8_t(rng());
        (void)nfa_sae_6ghz_policy(ies,n);
    }
    puts("SAE password/PMK separation, RSN/RSNXE/PMF/H2E preflight, 30000 malformed IE streams: OK");
}
