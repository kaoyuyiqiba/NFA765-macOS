/* Independent hostap reference: synthetic keys only. Never a real password. */
#include "includes.h"
#include "common.h"
#include "common/wpa_common.h"
#include <assert.h>
static void hex(const char *name,const uint8_t *p,size_t n) {
    printf("%s=",name);for(size_t i=0;i<n;++i)printf("%02x",p[i]);puts("");
}
int main(void) {
    uint8_t pmk[32],an[32],sn[32],frame[121],mic[16];
    const uint8_t aa[]={0x50,0xeb,0xf6,0x87,0x1e,0xac},spa[]={0xac,0xf2,0x3c,0x16,0x94,0x65};
    for(unsigned i=0;i<32;++i){pmk[i]=i;an[i]=i;sn[i]=255-i;}
    struct wpa_ptk ptk={0};
    assert(!wpa_pmk_to_ptk(pmk,32,"Pairwise key expansion",aa,spa,an,sn,&ptk,
        WPA_KEY_MGMT_SAE,WPA_CIPHER_CCMP,NULL,0,0));
    assert(ptk.kck_len==16 && ptk.kek_len==16 && ptk.tk_len==16);
    hex("kck",ptk.kck,16);hex("kek",ptk.kek,16);hex("tk",ptk.tk,16);
    for(unsigned i=0;i<sizeof(frame);++i)frame[i]=i*7;
    frame[0]=1;frame[1]=3;frame[2]=0;frame[3]=117;frame[5]=1;frame[6]=8;
    memset(frame+81,0,16);
    assert(!wpa_eapol_key_mic(ptk.kck,16,WPA_KEY_MGMT_SAE,0,frame,sizeof(frame),mic));
    hex("mic",mic,16);
}
