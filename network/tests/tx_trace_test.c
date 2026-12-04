/* Exercise the production metadata path with valid and corrupted packets. */
#include "../adapter/internal.h"
#include <qwzmac/tx_trace.h>
void nfa_test_trace_blob(const void *,size_t);
static struct qwzmac_tx_trace trace;
static struct qwzmac_tx_trace_page page;
#define CHECK(x) do{++*checks;if(!(x)){++*failures;qwzmac_log("FAIL trace %d: %s\n",__LINE__,#x);}}while(0)
static void put16(uint8_t *p,unsigned v){p[0]=v>>8;p[1]=v;}
static void put32(uint8_t *p,uint32_t v){put16(p,v>>16);put16(p+2,v);}
static uint32_t csum(const uint8_t *p,unsigned n)
{uint32_t v=0;for(unsigned i=0;i<n;i+=2)v+=(uint32_t)p[i]<<8|(i+1<n?p[i+1]:0);return v;}
static uint16_t finish(uint32_t v){v=(v&65535)+(v>>16);v=(v&65535)+(v>>16);return ~v;}
static void fixture(uint8_t *eth,uint8_t *wifi)
{
 memset(eth,0,83);memcpy(eth,"\x00\x11\x22\x33\x44\x55\x66\x77\x88\x99\xaa\xbb\x08\x00",14);
 uint8_t *ip=eth+14,*tcp=ip+20;ip[0]=0x45;put16(ip+2,69);put16(ip+4,0x1234);ip[8]=64;ip[9]=6;
 put32(ip+12,0xc0a8329d);put32(ip+16,0xc0a832f0);put16(tcp,49123);put16(tcp+2,5201);
 put32(tcp+4,0xfffffff0);put32(tcp+8,789);tcp[12]=0x80;tcp[13]=0x18;put16(tcp+14,4096);
 tcp[20]=tcp[21]=1;tcp[22]=8;tcp[23]=10;put32(tcp+24,0x1a2b3c4d);put32(tcp+28,0xffeeddcc);
 for(unsigned i=0;i<17;++i)tcp[32+i]=i*13+7;
 put16(ip+10,finish(csum(ip,20)));put16(tcp+16,finish(csum(ip+12,8)+6+49+csum(tcp,49)));
 memset(wifi,0,101);wifi[0]=8;wifi[1]=1;wifi[22]=0xf0;wifi[23]=0xff;
 memcpy(wifi+10,eth+6,6);memcpy(wifi+16,eth,6);memcpy(wifi+24,"\xaa\xaa\x03\0\0\0\x08\0",8);memcpy(wifi+32,ip,69);
}
void test_tx_trace(int *checks,int *failures)
{
 uint8_t eth[83],wifi[101];fixture(eth,wifi);qwzmac_tx_trace_config(1,0xc0a832f0,5201);qwzmac_tx_trace_init(&trace);
 struct mbuf *e=m_devget((char *)eth,sizeof(eth),0),*w=m_devget((char *)wifi,sizeof(wifi),0);CHECK(e && w);
 struct qwzmac_tx_stamp s;qwzmac_tx_trace_prepare(&trace,e,&s,10);
 CHECK(s.packet_id==1 && s.seq==0xfffffff0 && s.payload==17 && s.ip_id==0x1234);
 CHECK(s.tsval==0x1a2b3c4d && s.tsecr==0xffeeddcc && !s.integrity);
 qwzmac_tx_trace_encap(&trace,w,&s);CHECK(s.l3_hash_pre==s.l3_hash_post && !s.integrity);
 CHECK(s.seq80211==0xfff0 && trace.encap_checks==1 && !trace.encap_mismatches);
 uint32_t info[5]={1,2,3,4,5};qwzmac_tx_trace_submit(&trace,&s,0,27,5,info,20);
 CHECK(trace.events==1 && s.stage==QWZ_TX_SUBMIT && trace.ring[0].packet.tcl_info[4]==5);
 struct hal_tx_status hw={.buf_rel_source=HAL_WBM_REL_SRC_MODULE_TQM,.status=3,.try_cnt=7,.peer_id=41,.tid=6,.ppdu_id=123,.flags=HAL_TX_STATUS_FLAGS_FIRST_MSDU,.rate_stats=0x80001234};
 qwzmac_tx_trace_complete(&trace,&s,&hw,100,QWZ_TX_DMA_CHANGED);
 CHECK(!s.packet_id && trace.events==2 && trace.ring[1].packet.packet_id==1);
 CHECK(trace.ring[1].packet.hw_peer==41 && trace.ring[1].packet.hw_tid==6);
 CHECK(trace.ring[1].packet.status==3 && trace.ring[1].packet.first_msdu && trace.ring[1].packet.ppdu_id==123);
 CHECK(trace.ring[1].packet.integrity==QWZ_TX_DMA_CHANGED && trace.ring[1].packet.submit_ns==20);
 /* A changed TCP byte is detected after encapsulation. */
 qwzmac_tx_trace_prepare(&trace,e,&s,200);mtod(w,uint8_t *)[100]^=1;qwzmac_tx_trace_encap(&trace,w,&s);
 CHECK((s.integrity&(QWZ_TX_L3_CHANGED|QWZ_TX_BAD_TCP_POST))==(QWZ_TX_L3_CHANGED|QWZ_TX_BAD_TCP_POST));
 CHECK(trace.encap_mismatches==1);mtod(w,uint8_t *)[100]^=1;
 qwzmac_tx_trace_prepare(&trace,e,&s,200);mtod(w,uint8_t *)[16]^=1;qwzmac_tx_trace_encap(&trace,w,&s);
 CHECK(s.integrity==QWZ_TX_L2_CHANGED);mtod(w,uint8_t *)[16]^=1;
 qwzmac_tx_trace_prepare(&trace,e,&s,200);mtod(w,uint8_t *)[32+8]^=1;qwzmac_tx_trace_encap(&trace,w,&s);
 CHECK((s.integrity&(QWZ_TX_BAD_IP_POST|QWZ_TX_L3_CHANGED))==(QWZ_TX_BAD_IP_POST|QWZ_TX_L3_CHANGED));mtod(w,uint8_t *)[40]^=1;
 qwzmac_tx_trace_prepare(&trace,e,&s,200);unsigned orig=w->m_pkthdr.len;w->m_pkthdr.len=30;qwzmac_tx_trace_encap(&trace,w,&s);
 CHECK(s.integrity==QWZ_TX_POST_UNPARSED && trace.parse_failures==1 && trace.encap_mismatches==4);w->m_pkthdr.len=orig;
 qwzmac_tx_trace_failure(&trace,&s,ENOMEM);CHECK(trace.ring[2].packet.error==ENOMEM && trace.ring[2].packet.reserved==QWZ_TX_ENCAP);
 /* HTT status is preserved in a distinct source namespace. */
 qwzmac_tx_trace_prepare(&trace,e,&s,201);qwzmac_tx_trace_encap(&trace,w,&s);qwzmac_tx_trace_submit(&trace,&s,0,2,0,info,202);
 hw.buf_rel_source=HAL_WBM_REL_SRC_MODULE_FW;hw.status=HAL_WBM_REL_HTT_TX_COMP_STATUS_TTL;
 qwzmac_tx_trace_complete(&trace,&s,&hw,203,QWZ_TX_DMA_UNCHECKED);
 CHECK(trace.ring[4].packet.source==HAL_WBM_REL_SRC_MODULE_FW && trace.ring[4].packet.status==HAL_WBM_REL_HTT_TX_COMP_STATUS_TTL);
 /* Ring wrap and pagination explicitly report observation loss. */
 for(unsigned i=0;i<600;++i){qwzmac_tx_trace_prepare(&trace,e,&s,300+i);qwzmac_tx_trace_encap(&trace,w,&s);qwzmac_tx_trace_submit(&trace,&s,0,i,0,info,400+i);}
 qwzmac_tx_trace_read_page(&trace,0,&page,9999);
 CHECK(page.count==16 && page.oldest_event==trace.events-511 && page.missed_events==page.oldest_event-1);
 CHECK(page.records[0].event_id==page.oldest_event && page.next_event==page.oldest_event+15);
 nfa_test_trace_blob(&page,sizeof(page));
 uint64_t cursor=page.next_event;qwzmac_tx_trace_read_page(&trace,cursor,&page,9999);CHECK(!page.missed_events && page.records[0].event_id==cursor+1);
 qwzmac_tx_trace_read_page(&trace,trace.events,&page,9999);CHECK(!page.count && page.next_event==trace.events);
 qwzmac_tx_trace_read_page(&trace,UINT64_MAX,&page,9999);CHECK(!page.count && page.next_event==UINT64_MAX);
 CHECK(sizeof(page)<4096 && sizeof(trace)<100000);
 /* Bad checksum, filtering, truncated options/IPv4 and disabled state. */
 mtod(e,uint8_t *)[82]^=1;qwzmac_tx_trace_prepare(&trace,e,&s,200);CHECK(s.integrity==QWZ_TX_BAD_TCP_PRE);mtod(e,uint8_t *)[82]^=1;
 mtod(e,uint8_t *)[14+16]^=1;qwzmac_tx_trace_prepare(&trace,e,&s,200);CHECK(!s.packet_id);mtod(e,uint8_t *)[30]^=1;
 mtod(e,uint8_t *)[14+2]=255;qwzmac_tx_trace_prepare(&trace,e,&s,200);CHECK(!s.packet_id);mtod(e,uint8_t *)[16]=0;
 mtod(e,uint8_t *)[14+20+23]=1;qwzmac_tx_trace_prepare(&trace,e,&s,200);CHECK(!s.packet_id);mtod(e,uint8_t *)[57]=10;
 trace.enabled=0;qwzmac_tx_trace_prepare(&trace,e,&s,200);CHECK(!s.packet_id);
 qwzmac_tx_trace_config(0,0,0);m_freem(e);m_freem(w);
 qwzmac_log("TX trace layout: stamp=%zu page=%zu ring=%zu\n",sizeof(s),sizeof(page),sizeof(trace));
}
