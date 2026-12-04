/* Actual production IE parser, regulatory permission and candidate lifecycle. */
#include "../compat/include/qwzmac/sixghz_join.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <random>
static void append(std::vector<uint8_t>&v,uint8_t id,const std::vector<uint8_t>&p)
{v.push_back(id);v.push_back(p.size());v.insert(v.end(),p.begin(),p.end());}
int main() {
    auto *s=new qwzmac_6_state{};
    qwzmac_6_reg_reset(s);qwzmac_6_add_rule(s,5925,7125,160,0,17,0);
    assert(!qwzmac_6_tx_allowed(s,6135,6135,20,0));
    qwzmac_6_tx_add(s,0,5925,7125,160,0,17,0,1,-5);
    assert(qwzmac_6_tx_allowed(s,6135,6135,20,0));
    assert(!qwzmac_6_tx_allowed(s,6135,6135,20,1));
    assert(!qwzmac_6_tx_allowed(s,6135,6135,80,0)); // invalid primary/center combination
    assert(qwzmac_6_tx_allowed(s,6135,6145,80,0));
    for(unsigned bit:{0U,1U,3U,6U,11U}) {
        s->tx_rules[0].flags=1U<<bit;assert(!qwzmac_6_tx_allowed(s,6135,6135,20,0));
    }
    s->tx_rules[0].flags=1U<<8;
    assert(qwzmac_6_tx_allowed(s,6135,6135,20,0));assert(!qwzmac_6_tx_allowed(s,6135,6185,160,0));
    s->tx_rules[0].flags=0;
    qwzmac_scan_bss b={};b.freq_mhz=6135;b.channel=37;b.capability=0x11;
    b.ssid_len=8;memcpy(b.ssid,"TestNet6",8);b.bssid[0]=2;b.bssid[5]=9;
    std::vector<uint8_t> ies;
    append(ies,48,{1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,8,0xc0,0});
    append(ies,244,{0x20});
    std::vector<uint8_t> he(22);he[0]=35;he[18]=he[20]=0xfa;he[19]=he[21]=0xff;
    append(ies,255,he);
    append(ies,255,{36,0,0,2,0,0xfa,0xff,37,3,39,0,0});
    append(ies,255,{59,0xb8,0xc3});
    const size_t tpe=ies.size();append(ies,195,{24,0xf5}); // -5.5 dBm/MHz => floor -6 + 13 = 7
    memcpy(b.ies,ies.data(),ies.size());b.ie_len=ies.size();
    struct qwzmac_6_profile p;
    assert(qwzmac_6_profile(&b,&p));assert(p.ap_type==0 && p.power20==7 && p.operation[0]==37);
    b.ies[tpe+3]=0xf6;assert(qwzmac_6_profile(&b,&p) && p.power20==8);
    b.ies[tpe+2]=0x58;assert(!qwzmac_6_profile(&b,&p)); // subordinate-only TPE cannot authorize regular client
    memcpy(b.ies,ies.data(),ies.size());
    append(ies,195,{0x58,100});memcpy(b.ies,ies.data(),ies.size());b.ie_len=ies.size();
    assert(qwzmac_6_profile(&b,&p) && p.power20==7);
    assert(p.power[1]==7 && p.power[2]==7 && p.power[3]==7);
    auto valid=b;
    unsigned center=0;
    const uint8_t wideop[]={37,3,39,47,0};
    assert(qwzmac_6_operation(wideop,6135,&center)==160 && center==6185);
    for(unsigned ch=1;ch<=233;ch+=4) {
        unsigned f=5950+5*ch;
        for(unsigned w:{20U,40U,80U,160U}) {
            unsigned c=5945+((f-5945)/w)*w+w/2;
            assert(qwzmac_6_center_valid(f,c,w)==(c+w/2<=7125));
        }
    }
    assert(!qwzmac_6_center_valid(6135,6185,80));
    assert(qwzmac_6_center_valid(5935,5935,20));
    assert(!qwzmac_6_center_valid(5935,5945,40));
    const uint8_t op8080[]={37,3,39,103,0};
    assert(qwzmac_6_operation(op8080,6135,&center)==80 && center==6145);
    const uint8_t invalidop[]={37,3,39,40,0};
    assert(!qwzmac_6_operation(invalidop,6135,&center));
    // EIRP indices are 20/40/80/160. Intersect them with conservative 20 limit.
    b=valid;b.ies[tpe+2]=0x13;b.ies[tpe+1]=5;
    b.ies[tpe+3]=40;b.ies[tpe+4]=36;b.ies[tpe+5]=32;b.ies[tpe+6]=28;
    b.ie_len=tpe+7;
    assert(qwzmac_6_profile(&b,&p) && p.power20==20 && p.power[2]==16 && p.power[3]==14);
    b.ies[tpe+2]=0x10;b.ies[tpe+1]=2;b.ie_len=tpe+4;
    assert(qwzmac_6_profile(&b,&p) && p.power[0]==20 && p.power[1]<0 && p.power[3]<0);
    // An overlapping narrow/prohibited rule cannot be bypassed by a broad rule.
    qwzmac_6_tx_add(s,0,6105,6145,20,1U<<7,17,0,0,0);
    assert(!qwzmac_6_tx_allowed(s,6135,6185,160,0));
    assert(qwzmac_6_tx_allowed(s,6135,6135,20,0));--s->tx_rule_count;
    // Missing secondary discovery permission must prevent a wide TX plan.
    auto saved=s->channels[12];s->channels[12].freq=0;
    assert(!qwzmac_6_tx_allowed(s,6135,6185,160,0));s->channels[12]=saved;

    for(unsigned i=0;i<valid.ie_len;++i) {
        b=valid;b.ie_len=i;
        // Truncation must never produce a profile without the default TPE.
        if(i<tpe+4) assert(!qwzmac_6_profile(&b,&p));
        else (void)qwzmac_6_profile(&b,&p);
    }
    b=valid;b.channel=1;assert(!qwzmac_6_profile(&b,&p));
    b=valid;b.freq_mhz=2412;assert(!qwzmac_6_profile(&b,&p));
    b=valid;b.capability&=~16;assert(!qwzmac_6_profile(&b,&p));
    b=valid;s->bss[0]=b;s->bss_count=1;
    qwzmac_6_cache_observation(s,6135,b.bssid,1000);
    assert(qwzmac_6_join_candidate(s,6135,b.bssid,b.ssid,8,1000));
    s->bss_count=0;
    assert(qwzmac_6_join_candidate(s,6135,b.bssid,b.ssid,8,16000));
    assert(!qwzmac_6_join_candidate(s,6135,b.bssid,b.ssid,8,16001));
    assert(!qwzmac_6_join_candidate(s,6135,b.bssid,b.ssid,8,999));
    assert(!qwzmac_6_join_candidate(s,5975,b.bssid,b.ssid,8,1000));
    assert(!qwzmac_6_join_candidate(s,6135,b.bssid,b.ssid,7,1000));
    const auto epoch=s->regulatory_epoch;qwzmac_6_reg_reset(s);assert(s->regulatory_epoch!=epoch);
    qwzmac_6_add_rule(s,5925,7125,160,0,17,0);
    assert(!qwzmac_6_join_candidate(s,6135,b.bssid,b.ssid,8,1000));
    assert(!qwzmac_6_tx_allowed(s,6135,6135,20,0));
    std::mt19937 rng(680);
    for(unsigned n=0;n<30000;++n) {
        b=valid;b.ie_len=rng()%sizeof(b.ies);
        for(unsigned j=0;j<b.ie_len;++j)b.ies[j]=uint8_t(rng());
        (void)qwzmac_6_profile(&b,&p);
    }
    delete s;puts("6GHz production HE/TPE/PSD/IE-bounds/fuzz and candidate age/epoch tests: OK");
}
