/* HE 6 GHz channel definition, following Linux v6.6 mac80211/util.c.
 * GPL-2.0-only. No EHT/320 MHz or discontiguous 80+80 operation. */
#ifndef QWZMAC_SIXGHZ_CHANNEL_H
#define QWZMAC_SIXGHZ_CHANNEL_H
#include <stdint.h>
static inline int qwzmac_6_center_valid(unsigned primary, unsigned center,
    unsigned width) {
    if (primary==5935) return width==20 && center==primary;
    if (primary<5955 || primary>7115 || (primary-5955)%20 ||
        (width!=20 && width!=40 && width!=80 && width!=160)) return 0;
    unsigned base=5945+width/2;
    if (center<base || center+width/2>7125 || (center-base)%width) return 0;
    unsigned low=center-width/2;
    return primary>=low+10 && primary+10<=center+width/2 &&
        !((primary-low-10)%20);
}
/* Width code 3 with CCFS1=0 is 80 MHz (Linux compatibility rule).
 * A difference of 8 denotes contiguous 160, otherwise retain primary 80
 * only for a valid discontiguous 80+80 definition. */
static inline unsigned qwzmac_6_operation(const uint8_t op[5],
    unsigned primary, unsigned *center) {
    if (!op || !center || (primary==5935 ? 2 : (primary-5950)/5)!=op[0] ||
        ((op[1]>>3)&7)>2) return 0;
    unsigned code=op[1]&3, width=20U<<code;
    unsigned c=op[2]==2 && code==0 ? 5935 : 5950+5U*op[2];
    if (code<3 && op[3]) return 0;
    if (code==3) {
        width=80;
        if (op[3]) {
            int diff=(int)op[3]-(int)op[2];if(diff<0)diff=-diff;
            if (diff==8) {
                if (!qwzmac_6_center_valid(primary,c,80)) return 0;
                width=160;c=5950+5U*op[3];
            } else {
                unsigned other=5950+5U*op[3];
                if (diff<=16 || !qwzmac_6_center_valid(other-30,other,80)) return 0;
            }
        }
    }
    if (!qwzmac_6_center_valid(primary,c,width)) return 0;
    *center=c;return width;
}
/* Primary-containing half when lowering a contiguous channel definition. */
static inline unsigned qwzmac_6_narrow_center(unsigned primary,
    unsigned center,unsigned width) {
    return primary<center ? center-width/4 : center+width/4;
}
#endif
