/* 6 GHz HE/SAE BSS parsing; GPL-2.0-only. Wire fields follow hostap 2.11
 * ieee802_11_defs.h and Linux v6.6 ieee80211.h. No radio operations. */
#ifndef QWZMAC_SIXGHZ_JOIN_H
#define QWZMAC_SIXGHZ_JOIN_H
#include "sixghz.h"
#include "../../../auth/sae_policy.h"
struct qwzmac_6_profile {
    const uint8_t *rsn, *hecap, *heop;
    uint16_t cap6;
    uint8_t operation[5], ap_type;
    int power20;
    int power[4]; /* conservative EIRP ceilings for 20/40/80/160 */
};
static inline int qwzmac_6_profile(const struct qwzmac_scan_bss *b,
    struct qwzmac_6_profile *out) {
    struct qwzmac_6_profile p; memset(&p,0,sizeof(p));p.power20=127;
    for(unsigned i=0;i<4;++i)p.power[i]=127;
    if (!b || !out || b->ie_len>sizeof(b->ies) ||
        b->channel!=qwzmac_6_number(b->freq_mhz) || !b->channel ||
        !(b->capability&1) || !(b->capability&16) ||
        nfa_sae_6ghz_policy(b->ies,b->ie_len)!=NFA_SAE_POLICY_OK) return 0;
    int have_cap6=0,have_tpe=0;
    for (size_t off=0;off<b->ie_len;) {
        const uint8_t *e=b->ies+off; size_t size=(size_t)e[1]+2;
        if (e[0]==48) p.rsn=e;
        /* Default regular client's regulatory TPE, in signed half-dBm.
         * A uniform PSD (count 0) applies to every primary 20 MHz segment.
         * Subordinate-device limits must never raise the default limit. */
        if (e[0]==195) {
            if (e[1]<2) return 0;
            unsigned count=e[2]&7,interpretation=(e[2]>>3)&7,category=e[2]>>6;
            if (category==0 && ((interpretation==3 && count==0) ||
                (interpretation==2 && count<=4))) {
                if (e[1]!=(interpretation==3 ? 2 : count+2)) return 0;
                int half=(int8_t)e[3];
                int limit=half<0 ? -((-half+1)/2) : half/2;
                if (interpretation==3) limit+=13; /* floor(10 log10(20)) */
                if (limit<p.power20) p.power20=limit;
                for (unsigned i=0;i<4;++i) {
                    /* Count is the largest EIRP bandwidth index provided.
                     * Without that index, fall back to a narrower plan. */
                    int wide_limit=-128;
                    if (interpretation==3) wide_limit=limit;
                    else if (i<=count) {
                        int h=(int8_t)e[3+i];
                        wide_limit=h<0 ? -((-h+1)/2) : h/2;
                        if (wide_limit>limit) wide_limit=limit;
                    }
                    if (wide_limit<p.power[i])p.power[i]=wide_limit;
                }
                have_tpe=1;
            }
        }
        if (e[0]==255 && e[1]) {
            if (e[2]==35) {
                if (p.hecap || e[1]<22) return 0;
                /* 6 MAC + 11 PHY + minimum 4 MCS bytes, after extension ID. */
                unsigned mcs=4;
                if (e[9]&0x08) mcs+=4;
                if (e[9]&0x10) mcs+=4;
                if (e[1]<1+17+mcs) return 0;
                p.hecap=e;
            } else if (e[2]==36) {
                if (p.heop || e[1]<7) return 0;
                const uint8_t *d=e+3;
                unsigned offset=6;
                if (d[1]&0x40) offset+=3;
                if (d[1]&0x80) offset+=1;
                if (!(d[2]&2) || e[1]<1+offset+5) return 0;
                memcpy(p.operation,d+offset,5);
                unsigned center;
                if (!qwzmac_6_operation(p.operation,b->freq_mhz,&center)) return 0;
                p.ap_type=(p.operation[1]>>3)&7;
                if (p.ap_type>2) return 0;
                p.heop=e;
            } else if (e[2]==59) {
                if (have_cap6++ || e[1]!=3) return 0;
                p.cap6=nfa_sae_le16(e+3);
                /* SMPS value 2 and maximum MPDU value 3 are reserved. */
                if (((p.cap6>>9)&3)==2 || ((p.cap6>>6)&3)==3) return 0;
            }
        }
        off+=size;
    }
    if (!p.rsn || !p.hecap || !p.heop || !have_cap6 || !have_tpe) return 0;
    *out=p;return 1;
}
#endif
