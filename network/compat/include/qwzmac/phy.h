/* NFA765 PHY arithmetic and bounded HE PPE decoding. GPL-2.0-only.
 * Rate units are bit/s; no rounding to a requested/theoretical link speed.
 */
#ifndef QWZMAC_PHY_H
#define QWZMAC_PHY_H
#include <stdint.h>
#include <stddef.h>

#define QWZMAC_HE_PPE_MAX 25
static inline uint16_t
qwzmac_mcs_map(unsigned nss, unsigned maximum)
{
    uint16_t map = 0xffff;
    for (unsigned i = 0; i < nss && i < 8; ++i)
        map = (map & ~(3U << (2*i))) | ((maximum & 3) << (2*i));
    return map;
}
static inline uint16_t
qwzmac_mcs_intersect(uint16_t a, uint16_t b)
{
    uint16_t map = 0xffff;
    for (unsigned i = 0; i < 8; ++i) {
        unsigned x=(a>>(2*i))&3, y=(b>>(2*i))&3;
        unsigned v=x==3 || y==3 ? 3 : x<y ? x : y;
        map = (map & ~(3U << (2*i))) | (v << (2*i));
    }
    return map;
}
static inline unsigned
qwzmac_mcs_nss(uint16_t map)
{
    unsigned nss = 0;
    /* A contiguous stream set: a hole is not an extra usable stream. */
    while (nss < 8 && ((map >> (2*nss)) & 3) != 3) ++nss;
    return nss;
}
static inline unsigned
qwzmac_ppe_size(uint8_t header)
{
    unsigned ru=0, mask=(header>>3)&15;
    for (unsigned i=0;i<4;++i) ru += (mask>>i)&1;
    return ru ? (7 + 6*((header&7)+1)*ru + 7)/8 : 0;
}
static inline int
qwzmac_ppe_decode(const uint8_t *bytes, size_t length,
    uint32_t *nss_m1, uint32_t *ru_mask, uint32_t values[8])
{
    if (!bytes || !length || !nss_m1 || !ru_mask || !values) return 0;
    unsigned size=qwzmac_ppe_size(bytes[0]);
    if (!size || size>length || size>QWZMAC_HE_PPE_MAX) return 0;
    *nss_m1=bytes[0]&7; *ru_mask=(bytes[0]>>3)&15;
    for (unsigned i=0;i<8;++i) values[i]=0;
    unsigned bit=7;
    for (unsigned n=0;n<=*nss_m1;++n)
        for (unsigned ru=0;ru<4;++ru) if (*ru_mask & (1U<<ru)) {
            unsigned v=0;
            for (unsigned j=0;j<6;++j,++bit)
                v |= ((bytes[bit/8]>>(bit%8))&1U)<<j;
            values[n] |= v<<(6*ru);
        }
    return (int)size;
}
/* Only standards-defined contiguous 5 GHz segments, never 80+80. */
static inline int
qwzmac_center_valid(unsigned primary, unsigned center, unsigned width)
{
    static const uint8_t centers80[]={42,58,106,122,138,155,171};
    static const uint8_t centers160[]={50,114,163};
    const uint8_t *centers=width==160 ? centers160 : centers80;
    size_t count=width==160 ? sizeof(centers160) : sizeof(centers80);
    if (width!=80 && width!=160) return 0;
    int found=0;
    for (size_t i=0;i<count;++i) if (center==centers[i]) found=1;
    if (!found) return 0;
    int delta=(int)primary-(int)center;
    if (delta<0) delta=-delta;
    return delta>0 && delta<(int)(width/10) && delta%4==2;
}
/* phy: 3 HT, 4 VHT, 5 HE. HT uses the combined MCS index 0..31. */
static inline uint64_t
qwzmac_legacy_rate(unsigned preamble, unsigned hardware_mcs)
{
    static const uint8_t ofdm[]={48,24,12,6,54,36,18,9};
    static const uint32_t cck[]={11000000,5500000,2000000,1000000};
    if (preamble==0 && hardware_mcs<8) return (uint64_t)ofdm[hardware_mcs]*1000000;
    if (preamble==1 && hardware_mcs<7) return cck[hardware_mcs & 3];
    return 0;
}
static inline uint64_t
qwzmac_he_ru_rate(unsigned tones, unsigned mcs, unsigned nss,
    unsigned gi_ns, int dcm)
{
    static const uint8_t sixths[]={3,6,9,12,18,24,27,30,36,40,45,50};
    unsigned nsd;
    switch (tones) {
    case 26: nsd=24; break;
    case 52: nsd=48; break;
    case 106: nsd=102; break;
    case 242: nsd=234; break;
    case 484: nsd=468; break;
    case 996: nsd=980; break;
    case 1992: nsd=1960; break;
    default: return 0;
    }
    if (!nss || nss>8 || mcs>11 ||
        (gi_ns!=800 && gi_ns!=1600 && gi_ns!=3200) ||
        (dcm && (nss>2 || (mcs!=0 && mcs!=1 && mcs!=3 && mcs!=4)))) return 0;
    return (uint64_t)nsd*sixths[mcs]*nss*1000000000ULL /
        (6ULL*(12800+gi_ns)*(dcm ? 2 : 1));
}
static inline uint64_t
qwzmac_phy_rate(unsigned phy, unsigned width, unsigned mcs, unsigned nss,
    unsigned gi_ns, int dcm)
{
    static const uint8_t sixths[]={3,6,9,12,18,24,27,30,36,40,45,50};
    unsigned nsd, symbol_ns;
    if (!nss || nss>8 || (width!=20 && width!=40 && width!=80 && width!=160)) return 0;
    if (phy==3) {
        if (mcs>31 || width>40 || mcs/8+1!=nss) return 0;
        mcs%=8;
    }
    if (phy==5) {
        if (mcs>11 || (gi_ns!=800 && gi_ns!=1600 && gi_ns!=3200)) return 0;
        if (dcm && (nss>2 || (mcs!=0 && mcs!=1 && mcs!=3 && mcs!=4))) return 0;
        nsd=width==160 ? 1960 : width==80 ? 980 : width==40 ? 468 : 234;
        symbol_ns=12800+gi_ns;
    } else if (phy==3 || phy==4) {
        if (mcs>9 || (gi_ns!=400 && gi_ns!=800) || dcm) return 0;
        /* VHT MCS9 at 20 MHz is invalid except with 3/6 streams. */
        if (phy==4 && width==20 && mcs==9 && nss%3) return 0;
        nsd=width==160 ? 468 : width==80 ? 234 : width==40 ? 108 : 52;
        symbol_ns=3200+gi_ns;
    } else return 0;
    return (uint64_t)nsd*sixths[mcs]*nss*1000000000ULL /
        (6ULL*symbol_ns*(dcm ? 2 : 1));
}
#endif
