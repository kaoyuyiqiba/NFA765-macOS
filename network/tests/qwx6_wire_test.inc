/* Replay the complete WMI events captured from this card on 0.6.4.
 * Both tags require the extended 16-byte payload; a short legacy rule
 * must never be reinterpreted as an extended rule with PSD. */
#include "fixtures/wcn6855-reg-064.h"
static struct mbuf *captured_fixture(unsigned index)
{
    struct mbuf *m=m_gethdr(M_NOWAIT,MT_DATA);
    size_t n=sizeof(captured_reg_0);
    MCLGETL(m,M_NOWAIT,n);
    memcpy(mtod(m,void *),captured_regs[index],n);
    m->m_len=m->m_pkthdr.len=n;
    return m;
}
static void test_qwx6_wire(int *checks,int *failures)
{
    CHECK(WMI_TAG_REGULATORY_RULE_STRUCT==0x260);
    for(unsigned i=0;i<4;++i) {
        CHECK(parse(captured_fixture(i))==0);
        CHECK(six_sc.sixghz.count==60);
        CHECK(qwzmac_6_find(&six_sc.sixghz,6135));
        CHECK(!six_sc.sixghz.reg.reason);
        CHECK(qwzmac_6_tx_allowed(&six_sc.sixghz,6135,6135,20,0));
        int found_psd=0;
        for(unsigned j=0;j<six_sc.sixghz.tx_rule_count;++j) {
            const struct qwzmac_6_tx_rule *r=&six_sc.sixghz.tx_rules[j];
            if(r->ap_type==0 && r->start<=6125 && r->end>=6145)
                found_psd|=r->psd_valid && r->psd==-1 && r->power==24;
        }
        CHECK(found_psd);
        int vlp_psd=0;
        for(unsigned j=0;j<six_sc.sixghz.tx_rule_count;++j) {
            const struct qwzmac_6_tx_rule *r=&six_sc.sixghz.tx_rules[j];
            if(r->ap_type==2)vlp_psd|=r->psd_valid && r->psd==-5 && r->power==17;
        }
        CHECK(vlp_psd);

    }
    struct mbuf *m=captured_fixture(0);
    uint32_t *h=(void *)(mtod(m,uint8_t *)+320);
    *h=FIELD_PREP(WMI_TLV_TAG,WMI_TAG_REGULATORY_RULE_EXT_STRUCT)|FIELD_PREP(WMI_TLV_LEN,16);
    CHECK(parse(m)==0);CHECK(six_sc.sixghz.count==60); /* mixed known tags */
    m=captured_fixture(0);h=(void *)(mtod(m,uint8_t *)+320);
    *h=FIELD_PREP(WMI_TLV_TAG,WMI_TAG_REGULATORY_RULE_STRUCT)|FIELD_PREP(WMI_TLV_LEN,12);
    CHECK(parse(m)==EPROTO);CHECK(six_sc.sixghz.reg.reason==6);
    CHECK(!six_sc.sixghz.count); /* a genuine short legacy record is rejected */
    CHECK(parse(captured_fixture(0))==0);
    m=captured_fixture(1);h=(void *)(mtod(m,uint8_t *)+320);*h=0;
    CHECK(parse(m)==EPROTO);CHECK(six_sc.sixghz.reg.reason==5);
    CHECK(six_sc.sixghz.count==60); /* unrelated malformed phy1 cannot erase phy0 */
    m=captured_fixture(0);h=(void *)(mtod(m,uint8_t *)+320);*h=0;
    CHECK(parse(m)==EPROTO);CHECK(!six_sc.sixghz.count);
    m=captured_fixture(0);m->m_len=m->m_pkthdr.len-=1;
    CHECK(parse(m)==EPROTO);CHECK(six_sc.sixghz.reg.reason==1);
}
