/* SAE management MPDU codec. BSD-3-Clause (auth/LICENSE).
 * This is not yet wired to qwx WMI management RX/TX.
 */
#include "../auth/nfa_auth_mgmt.h"
#if defined(_KERNEL)
#include <sys/systm.h>
#else
#include <string.h>
#endif
static unsigned le16(const uint8_t *p){return p[0]|(unsigned)p[1]<<8;}
static int address(const uint8_t a[6])
{
    unsigned any=0;for(unsigned i=0;i<6;++i)any|=a[i];
    return any&&!(a[0]&1);
}
int nfa_auth_mgmt_build(const struct nfa_auth_identity *id, const struct nfa_auth_tx *tx,
    unsigned sequence, struct nfa_auth_mpdu *out)
{
    if (!out) return NFA_AUTH_BAD_ARGUMENT;
    memset(out,0,sizeof(*out));
    if (!id||!tx||!address(id->own)||!address(id->peer)||!memcmp(id->own,id->peer,6)||
        id->reserved||!id->ssid_len||id->ssid_len>32||sequence>4095||
        tx->version!=NFA_AUTH_VERSION||tx->size!=sizeof(*tx)||!tx->generation||tx->reserved||
        tx->frequency_mhz!=id->frequency_mhz||tx->body_len<6||tx->body_len>NFA_AUTH_MAX_BODY||
        le16(tx->body)!=3) return NFA_AUTH_BAD_ARGUMENT;
    unsigned f=id->frequency_mhz,seq=le16(tx->body+2),status=le16(tx->body+4);
    if (!(f==5935||(f>=5955&&f<=7115&&(f-5955)%20==0))||
        (seq==1&&(status!=126||tx->body_len<104||le16(tx->body+6)!=19))||
        (seq==2&&(status||tx->body_len!=40))||(seq!=1&&seq!=2))return NFA_AUTH_BAD_ARGUMENT;
    uint8_t *p=out->bytes;p[0]=0xb0; /* version 0, management, authentication */
    memcpy(p+4,id->peer,6);memcpy(p+10,id->own,6);memcpy(p+16,id->peer,6);
    p[22]=(uint8_t)(sequence<<4);p[23]=(uint8_t)(sequence>>4);
    memcpy(p+24,tx->body,tx->body_len);out->len=(uint16_t)(24+tx->body_len);
    return NFA_AUTH_OK;
}
int nfa_auth_broker_rx_mpdu(struct nfa_auth_broker *b, uint64_t generation,
    uint16_t frequency,const uint8_t *p,size_t len,uint64_t now)
{
    /* Only a complete, unencrypted, non-DS auth MPDU, without FCS. */
    if (!p||len<30||len>24+NFA_AUTH_MAX_BODY||p[0]!=0xb0||
        (p[1]&~0x38U)||(p[22]&15))return NFA_AUTH_BAD_ARGUMENT;
    return nfa_auth_broker_rx(b,generation,frequency,p+4,p+10,p+16,p+24,len-24,now);
}
