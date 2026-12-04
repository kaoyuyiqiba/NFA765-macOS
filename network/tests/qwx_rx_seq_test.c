/* Actual net80211 sequence check under interleaved hardware REO delivery.
 * SPDX-License-Identifier: GPL-2.0-only */
#include "../adapter/internal.h"
#include "../build/test/rx_seq_impl.c"

#define CHECK(c) do { ++*checks; if (!(c)) { ++*failures; \
 qwzmac_log("FAIL RX sequence %d: %s\n",__LINE__,#c); } } while (0)

static void frame(struct ieee80211_qosframe *wh, unsigned seq, unsigned tid)
{
    memset(wh, 0, sizeof(*wh));
    wh->i_fc[0]=IEEE80211_FC0_TYPE_DATA|IEEE80211_FC0_SUBTYPE_QOS;
    wh->i_fc[1]=IEEE80211_FC1_DIR_FROMDS;
    wh->i_addr1[0]=0x38;
    *(uint16_t *)wh->i_seq=htole16(seq<<IEEE80211_SEQ_SEQ_SHIFT);
    *(uint16_t *)wh->i_qos=htole16(tid);
}

void test_qwx_rx_seq(int *checks, int *failures)
{
    struct ieee80211com ic={0};
    struct ieee80211_node ni={0};
    struct ieee80211_qosframe wh;
    struct ieee80211_rxinfo rxi={0};
    ic.ic_state=IEEE80211_S_RUN;
    const struct ieee80211_frame *h=(const void *)&wh;
    /* Reproduce shared-TID state being overwritten by another RX ring. */
    frame(&wh,100,0); CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    frame(&wh,101,0); CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    frame(&wh,100,0); rxi.rxi_flags=IEEE80211_RXI_SAME_SEQ;
    CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==1);
    /* Hardware validated subframes may arrive after other rings' frames. */
    rxi.rxi_flags=IEEE80211_RXI_HW_DUP_VALIDATED|IEEE80211_RXI_AMPDU_DONE;
    frame(&wh,200,0); CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    frame(&wh,201,0); CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    rxi.rxi_flags|=IEEE80211_RXI_SAME_SEQ;
    frame(&wh,200,0); CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    frame(&wh,201,0); CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    /* Old hardware-validated/reordered traffic must not alter fallback state. */
    CHECK(ni.ni_qos_rxseqs[0]==101);
    CHECK(!(rxi.rxi_flags&IEEE80211_RXI_HWDEC));
    /* Software/raw/error delivery still rejects duplicate retry frames. */
    rxi.rxi_flags=0; frame(&wh,300,1);
    CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    wh.i_fc[1]|=IEEE80211_FC1_RETRY;
    CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==1);
    /* Group frames and management never inherit this exception. */
    rxi.rxi_flags=IEEE80211_RXI_HW_DUP_VALIDATED;
    wh.i_addr1[0]|=1;
    CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==1);
    frame(&wh,123,0); wh.i_fc[0]=IEEE80211_FC0_TYPE_MGT;
    CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    wh.i_fc[1]|=IEEE80211_FC1_RETRY;
    CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==1);
    /* Sequence wrap and normal ordered software A-MSDU remain accepted. */
    rxi.rxi_flags=0; frame(&wh,4095,2);
    CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    frame(&wh,0,2); CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
    rxi.rxi_flags=IEEE80211_RXI_SAME_SEQ;
    CHECK(ieee80211_rx_check_seq(&ic,&ni,h,&rxi)==0);
}
