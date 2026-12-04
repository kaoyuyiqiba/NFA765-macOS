/* 6 GHz passive discovery. Frequency identity is separate from net80211.
 * Linux v6.6 ath11k WMI layout/PSC reference; GPL-2.0-only. */
#ifndef QWZMAC_SIXGHZ_H
#define QWZMAC_SIXGHZ_H
#include <stdint.h>
#include <stddef.h>
#ifdef _KERNEL
#include <sys/systm.h>
#else
#include <string.h>
#endif
#include "attach.h"
#include "sixghz_channel.h"
#define QWZMAC_6_MAX_CHANS 60
#define QWZMAC_6_MAX_BSS 64
static inline int qwzmac_6_country_config(const char *value, size_t len, char out[3]) {
    out[0]=out[1]=out[2]=0;
    if (!len) return 1;
    if (!value || len!=2 || !((value[0]>='A' && value[0]<='Z' &&
        value[1]>='A' && value[1]<='Z') || (value[0]=='0' && value[1]=='0'))) return 0;
    out[0]=value[0];out[1]=value[1];return 1;
}
struct qwzmac_6_channel { uint16_t freq, number; uint8_t maxpower, antenna; };
#define QWZMAC_6_MAX_RULES 15
#define QWZMAC_6_JOIN_MAX_AGE_MS 15000U
struct qwzmac_6_tx_rule {
    uint16_t start, end, max_bw;
    uint32_t flags;
    uint8_t ap_type, power, antenna, psd_valid;
    int8_t psd;
};
struct qwzmac_6_cached_bss {
    struct qwzmac_scan_bss bss;
    uint64_t seen_ms, regulatory_epoch;
};
struct qwzmac_6_state {
    struct qwzmac_6_channel channels[QWZMAC_6_MAX_CHANS];
    struct qwzmac_scan_bss bss[QWZMAC_6_MAX_BSS];
    uint32_t count, bss_count, ticket;
    struct qwzmac_6_tx_rule tx_rules[QWZMAC_6_MAX_RULES];
    struct qwzmac_6_cached_bss cache[QWZMAC_6_MAX_BSS];
    uint32_t tx_rule_count, cache_count;
    uint64_t regulatory_epoch;
    uint64_t reg_events, reg_errors, scan_requests, rx_seen, rx_rejected;
    struct qwzmac_6_reg_debug reg;
    unsigned reg_dump_count;
};
static inline unsigned qwzmac_6_number(unsigned freq) {
    if (freq == 5935) return 2;
    if (freq < 5955 || freq > 7115 || (freq-5955)%20) return 0;
    return (freq-5950)/5;
}
static inline int qwzmac_6_psc(unsigned freq) {
    return freq >= 5975 && freq <= 7095 && (freq-5975)%80 == 0;
}
/* Counts follow Linux's LPI/SP/VLP AP lists, then LPI/SP/VLP client
 * lists (regular/subordinate). Hardware reserved client slots are not rules. */
static inline int qwzmac_6_layout(unsigned n2, unsigned n5,
    const uint32_t ap[3], const uint32_t client[3][2], unsigned client_type,
    size_t bytes, size_t rule_size, size_t *client_offset, size_t *total) {
    if (!rule_size || n2 > 10 || n5 > 10) return 0;
    size_t n=n2+n5;
    for (unsigned j=0;j<3;++j) { if (ap[j]>5) return 0; n+=ap[j]; }
    *client_offset=n;
    /* ath11k v6.6 does not reject an unselected/unknown client_type.
     * Only the two defined types can select client rules. Other values
     * retain Linux's Indoor AP receive-only discovery fallback. */
    if (client_type == 1) *client_offset+=client[0][0];
    for (unsigned j=0;j<3;++j) for (unsigned i=0;i<2;++i) {
        if (client[j][i]>5) return 0;
        n+=client[j][i];
    }
    if (!n || n > bytes/rule_size) return 0;
    *total=n; return 1;
}
static inline unsigned qwzmac_6_find(const struct qwzmac_6_state *s, unsigned freq) {
    for (unsigned i=0;i<s->count && i<QWZMAC_6_MAX_CHANS;++i)
        if (s->channels[i].freq==freq) return i+1;
    return 0;
}
/* All added channels are receive-only; no guessed world-domain fallback.
 * Per-rule power is retained only to encode the firmware channel table. */
static inline void qwzmac_6_add_rule(struct qwzmac_6_state *s,
    unsigned start, unsigned end, unsigned bw, unsigned disabled,
    unsigned power, unsigned antenna) {
    if (start < 5925 || end > 7125 || end <= start || bw < 20 || disabled) return;
    for (unsigned k=0;k<QWZMAC_6_MAX_CHANS;++k) {
        unsigned f=k==59 ? 5935 : 5955+20*k;
        if (f<start+10 || f+10>end) continue;
        unsigned n=qwzmac_6_find(s,f);
        if (!n) {
            if (s->count==QWZMAC_6_MAX_CHANS) return;
            n=++s->count; s->channels[n-1].freq=f;
            s->channels[n-1].number=qwzmac_6_number(f);
            s->channels[n-1].maxpower=power>127 ? 127 : power;
            s->channels[n-1].antenna=antenna>127 ? 127 : antenna;
        } else {
            if (power<s->channels[n-1].maxpower) s->channels[n-1].maxpower=power;
            if (antenna<s->channels[n-1].antenna) s->channels[n-1].antenna=antenna;
        }
    }
}
/* Validate the complete frame/IE chain before caching anything. Never truncate
 * an IE or synthesize legacy rates/DS parameters for a 6 GHz beacon. */
static inline int qwzmac_6_observe(struct qwzmac_6_state *s, uint32_t ticket,
    unsigned freq, const uint8_t *frame, size_t len, int rssi,
    const struct qwzmac_scan_request *request) {
    if (!ticket || !qwzmac_6_find(s,freq)) return 0;
    unsigned number=qwzmac_6_number(freq);
    if (request && request->restricted && !(request->channels6[number/8]&(1U<<(number%8)))) return 0;
    ++s->rx_seen;
    if (!frame || len<36 || len>4096 ||
        (frame[0]!=0x80 && frame[0]!=0x50) || (frame[1]&0xc3) ||
        (frame[16]&1)) { ++s->rx_rejected; return 0; }
    uint8_t nonzero=0;
    for (unsigned i=0;i<6;++i) nonzero|=frame[16+i];
    if (!nonzero) {++s->rx_rejected;return 0;}
    unsigned ssid_len=0, found=0; const uint8_t *ssid=NULL;
    for (size_t p=36;p<len;) {
        if (len-p<2 || frame[p+1]>len-p-2) { ++s->rx_rejected; return 0; }
        if (frame[p]==0) {
            if (found++ || frame[p+1]>32) { ++s->rx_rejected; return 0; }
            ssid_len=frame[p+1]; ssid=frame+p+2;
        }
        p+=2+frame[p+1];
    }
    if (!found) { ++s->rx_rejected; return 0; }
    if (request && request->ssid_len && (ssid_len!=request->ssid_len ||
        memcmp(ssid,request->ssid,ssid_len))) return 0;
    if (s->ticket!=ticket) { s->ticket=ticket;s->bss_count=0; }
    unsigned i=0;
    for (;i<s->bss_count;++i) if (s->bss[i].freq_mhz==freq &&
        !memcmp(s->bss[i].bssid,frame+16,6)) break;
    if (i==s->bss_count && i==QWZMAC_6_MAX_BSS) return 0;
    struct qwzmac_scan_bss b; memset(&b,0,sizeof(b));
    b.channel=qwzmac_6_number(freq);b.freq_mhz=freq;b.ssid_len=ssid_len;
    memcpy(b.ssid,ssid,ssid_len);memcpy(b.bssid,frame+16,6);
    b.interval=(uint16_t)(frame[32]|frame[33]<<8);
    b.capability=(uint16_t)(frame[34]|frame[35]<<8);b.rssi_dbm=rssi;
    /* Cache a complete IE stream. Large beacons must not lose RSN/RSNXE/HE
     * by truncation; the bridge's bounded IE capacity is explicit. */
    if (len-36>sizeof(b.ies)) { ++s->rx_rejected;return 0; }
    b.ie_len=(uint16_t)(len-36);memcpy(b.ies,frame+36,b.ie_len);
    s->bss[i]=b;if (i==s->bss_count) ++s->bss_count;
    return 1;
}
/* A new accepted regulatory event invalidates TX permissions and every
 * connection candidate, independently of the user-visible scan ticket. */
static inline void qwzmac_6_reg_reset(struct qwzmac_6_state *s) {
    s->count=s->bss_count=s->ticket=s->tx_rule_count=s->cache_count=0;
    if (!++s->regulatory_epoch) ++s->regulatory_epoch;
    memset(s->tx_rules,0,sizeof(s->tx_rules));
    memset(s->cache,0,sizeof(s->cache));
}
static inline void qwzmac_6_tx_add(struct qwzmac_6_state *s,
    unsigned ap_type, unsigned start, unsigned end, unsigned bw,
    uint32_t flags, unsigned power, unsigned antenna, unsigned psd_valid, int psd) {
    if (ap_type>2 || start<5925 || end>7125 || end<=start || bw<20 ||
        s->tx_rule_count==QWZMAC_6_MAX_RULES) return;
    struct qwzmac_6_tx_rule *r=&s->tx_rules[s->tx_rule_count++];
    r->start=start;r->end=end;r->max_bw=bw;r->flags=flags;r->ap_type=ap_type;
    r->power=power>127 ? 127 : power;r->antenna=antenna>127 ? 127 : antenna;
    r->psd_valid=!!psd_valid;r->psd=psd;
}
/* Client rules, selected by the AP's HE regulatory type, are mandatory.
 * Indoor AP discovery fallback does NOT authorize a station transmission.
 * No-IR/radar/no-OFDM and per-bandwidth exclusions remain enforced. */
static inline int qwzmac_6_tx_allowed(const struct qwzmac_6_state *s,
    unsigned primary, unsigned center, unsigned width, unsigned ap_type) {
    if (!qwzmac_6_center_valid(primary,center,width) ||
        !qwzmac_6_find(s,primary) || ap_type>2 ||
        (width!=20 && width!=40 && width!=80 && width!=160) || center<width/2)
        return 0;
    unsigned low=center-width/2, high=center+width/2;
    if (primary<low+10 || primary+10>high || (primary-low-10)%20) return 0;
    for (unsigned f=low+10;f<high;f+=20)
        if (!qwzmac_6_find(s,f)) return 0;
    uint32_t forbidden=(1U<<0)|(1U<<1)|(1U<<3)|(1U<<6)|(1U<<11);
    if (width>=40) forbidden|=1U<<4;
    if (width>=80) forbidden|=1U<<7;
    if (width>=160) forbidden|=1U<<8;
    /* A permissive covering rule must not override an overlapping ban. */
    for (unsigned i=0;i<s->tx_rule_count;++i) {
        const struct qwzmac_6_tx_rule *r=&s->tx_rules[i];
        if (r->ap_type==ap_type && r->start<high && r->end>low &&
            ((r->flags&forbidden) || r->max_bw<width)) return 0;
    }
    for (unsigned i=0;i<s->tx_rule_count;++i) {
        const struct qwzmac_6_tx_rule *r=&s->tx_rules[i];
        if (r->ap_type==ap_type && !(r->flags&forbidden) && r->max_bw>=width &&
            r->start<=low && r->end>=high) return 1;
    }
    return 0;
}
/* Cache only validated real scan observations, with frequency and rule epoch.
 * It survives a later empty scan; its short age bound prevents stale joins. */
static inline void qwzmac_6_cache_observation(struct qwzmac_6_state *s,
    unsigned freq, const uint8_t bssid[6], uint64_t now_ms) {
    if (!now_ms) return;
    const struct qwzmac_scan_bss *b=NULL;
    for (unsigned i=0;i<s->bss_count;++i)
        if (s->bss[i].freq_mhz==freq && !memcmp(s->bss[i].bssid,bssid,6)) b=&s->bss[i];
    if (!b) return;
    unsigned n=0, oldest=0;
    for (;n<s->cache_count;++n) {
        if (s->cache[n].bss.freq_mhz==freq && !memcmp(s->cache[n].bss.bssid,bssid,6)) break;
        if (s->cache[n].seen_ms<s->cache[oldest].seen_ms) oldest=n;
    }
    if (n==QWZMAC_6_MAX_BSS) n=oldest;
    else if (n==s->cache_count) ++s->cache_count;
    s->cache[n].bss=*b;s->cache[n].seen_ms=now_ms;
    s->cache[n].regulatory_epoch=s->regulatory_epoch;
}
static inline const struct qwzmac_scan_bss *qwzmac_6_join_candidate(
    const struct qwzmac_6_state *s, unsigned freq, const uint8_t bssid[6],
    const uint8_t *ssid, size_t ssid_len, uint64_t now_ms) {
    if (!ssid || !ssid_len || ssid_len>32 || !qwzmac_6_find(s,freq)) return NULL;
    for (unsigned i=0;i<s->cache_count;++i) {
        const struct qwzmac_6_cached_bss *c=&s->cache[i];
        if (c->regulatory_epoch==s->regulatory_epoch && c->seen_ms &&
            now_ms>=c->seen_ms && now_ms-c->seen_ms<=QWZMAC_6_JOIN_MAX_AGE_MS &&
            c->bss.freq_mhz==freq && !memcmp(c->bss.bssid,bssid,6) &&
            c->bss.ssid_len==ssid_len && !memcmp(c->bss.ssid,ssid,ssid_len)) return &c->bss;
    }
    return NULL;
}
#endif
