/* Same-packet metadata before native encap, descriptor publish and completion.
 * No payload retention, per-packet allocation, printf, timer or mutable ioctl.
 * Callers hold the backend spl lock. GPL-2.0-only. */
#include "internal.h"
#include <qwzmac/tx_trace.h>
static unsigned configured,peer,port;
void qwzmac_tx_trace_config(int enable,uint32_t p,unsigned n)
{ configured=enable && p && n && n<=65535;peer=p;port=n; }
void qwzmac_tx_trace_init(struct qwzmac_tx_trace *t)
{ memset(t,0,sizeof(*t));t->enabled=configured;t->peer_ip=peer;t->peer_port=port; }
static uint16_t be16(const uint8_t *b){return ((uint16_t)b[0]<<8)|b[1];}
static uint32_t be32(const uint8_t *b){return ((uint32_t)be16(b)<<16)|be16(b+2);}
static int valid_sum(uint32_t s){s=(s&65535)+(s>>16);s=(s&65535)+(s>>16);return s==65535;}
static uint32_t sum(const uint8_t *b,unsigned n)
{ uint32_t s=0;unsigned i;for(i=0;i+1<n;i+=2)s+=be16(b+i);if(n&1)s+=(uint32_t)b[n-1]<<8;return s; }
/* Header-only reads are bounded, then hash/checksum the exact declared IPv4
 * range in even-sized chunks. Hash equality is evidence, not a byte proof. */
static int parse(const struct qwzmac_tx_trace *t,struct mbuf *m,unsigned off,
 struct qwzmac_tx_stamp *s,uint64_t *hash,unsigned *bad)
{
 uint8_t h[128],chunk[256];unsigned len=m->m_pkthdr.len;
 if(m_length(m)<(int)len || off>len || len-off<40)return 0;
 unsigned n=len-off;if(n>sizeof(h))n=sizeof(h);m_copydata(m,off,n,h);
 unsigned ih=(h[0]&15)*4,total=be16(h+2);
 if((h[0]>>4)!=4 || h[9]!=6 || ih<20 || total<ih+20 || total>len-off ||
    ih+20>n || (be16(h+6)&0x3fff) || be32(h+16)!=t->peer_ip)return 0;
 const uint8_t *tcp=h+ih;unsigned th=(tcp[12]>>4)*4;
 if(be16(tcp+2)!=t->peer_port || th<20 || ih+th>n || total<=ih+th)return 0;
 s->local_ip=be32(h+12);s->peer_ip=be32(h+16);s->seq=be32(tcp+4);s->ack=be32(tcp+8);
 s->local_port=be16(tcp);s->peer_port=be16(tcp+2);s->ip_id=be16(h+4);s->ip_len=total;s->payload=total-ih-th;
 s->tsval=s->tsecr=0;
 for(unsigned i=20;i<th;) {
  unsigned k=tcp[i];if(!k)break;if(k==1){++i;continue;}
  if(i+1>=th || tcp[i+1]<2 || i+tcp[i+1]>th)return 0;
  if(k==8 && tcp[i+1]==10){s->tsval=be32(tcp+i+2);s->tsecr=be32(tcp+i+6);}i+=tcp[i+1];
 }
 uint64_t v=14695981039346656037ULL;uint32_t csum=sum(h+12,8)+6+total-ih;
 for(unsigned pos=0;pos<total;pos+=sizeof(chunk)) {
  unsigned take=total-pos;if(take>sizeof(chunk))take=sizeof(chunk);
  m_copydata(m,off+pos,take,chunk);
  for(unsigned i=0;i<take;++i)v=(v^chunk[i])*1099511628211ULL;
  if(pos+take>ih){unsigned begin=pos<ih?ih-pos:0;csum+=sum(chunk+begin,take-begin);}
 }
 *hash=v;*bad=(!valid_sum(sum(h,ih))?1:0)|(!valid_sum(csum)?2:0);return 1;
}
static void record(struct qwzmac_tx_trace *t,const struct qwzmac_tx_stamp *s)
{
 if(!t->enabled || !s->packet_id)return;
 uint64_t id=++t->events;struct qwzmac_tx_event *e=&t->ring[(id-1)%QWZMAC_TX_TRACE_CAPACITY];
 e->event_id=id;e->packet=*s;
}
void qwzmac_tx_trace_prepare(struct qwzmac_tx_trace *t,struct mbuf *m,struct qwzmac_tx_stamp *s,uint64_t now)
{
 memset(s,0,sizeof(*s));if(!t->enabled || m->m_pkthdr.len<14 || m_length(m)<14)return;
 uint8_t h[14];m_copydata(m,0,sizeof(h),h);if(be16(h+12)!=ETHERTYPE_IP)return;
 unsigned bad=0;if(!parse(t,m,14,s,&s->l3_hash_pre,&bad))return;
 s->packet_id=++t->packets;s->dequeue_ns=now;s->stage=QWZ_TX_PRE;s->integrity=bad;
 /* Save exact destination+source address fingerprint for post-encap check. */
 s->tcl_info[0]=be32(h);s->tcl_info[1]=be32(h+4);s->tcl_info[2]=be32(h+8);
}
void qwzmac_tx_trace_encap(struct qwzmac_tx_trace *t,struct mbuf *m,struct qwzmac_tx_stamp *s)
{
 if(!s->packet_id)return;
 ++t->encap_checks;s->stage=QWZ_TX_ENCAP;
 uint8_t h[40];unsigned n=m->m_pkthdr.len;if(n>sizeof(h))n=sizeof(h);
 if(n<32 || m_length(m)<(int)n){s->integrity|=QWZ_TX_POST_UNPARSED;++t->parse_failures;++t->encap_mismatches;return;}
 m_copydata(m,0,n,h);unsigned hdr=(h[1]&3)==3?30:24;
 if(h[0]&0x80)hdr+=2;
 s->fc=(uint16_t)h[0]|((uint16_t)h[1]<<8);s->seq80211=(uint16_t)h[22]|((uint16_t)h[23]<<8);
 /* Expected STA ToDS data: addr3 is Ethernet DA, addr2 Ethernet SA. */
 if((h[0]&0x0c)!=8 || (h[1]&3)!=1 || hdr+8>n ||
    memcmp(h+hdr,"\xaa\xaa\x03\0\0\0\x08\0",8)) {
  s->integrity|=QWZ_TX_POST_UNPARSED;++t->parse_failures;++t->encap_mismatches;return;
 }
 uint8_t eth[12];memcpy(eth,h+16,6);memcpy(eth+6,h+10,6);
 if(s->tcl_info[0]!=be32(eth) || s->tcl_info[1]!=be32(eth+4) || s->tcl_info[2]!=be32(eth+8))s->integrity|=QWZ_TX_L2_CHANGED;
 struct qwzmac_tx_stamp post={0};unsigned bad=0;
 if(!parse(t,m,hdr+8,&post,&s->l3_hash_post,&bad)){s->integrity|=QWZ_TX_POST_UNPARSED;++t->parse_failures;}
 else {
  s->integrity|=bad<<2;
  if(s->l3_hash_pre!=s->l3_hash_post || s->ip_len!=post.ip_len)s->integrity|=QWZ_TX_L3_CHANGED;
 }
 if(s->integrity & (QWZ_TX_L3_CHANGED|QWZ_TX_L2_CHANGED|QWZ_TX_POST_UNPARSED))++t->encap_mismatches;
 memset(s->tcl_info,0,sizeof(s->tcl_info));
}
void qwzmac_tx_trace_submit(struct qwzmac_tx_trace *t,struct qwzmac_tx_stamp *s,
 unsigned ring,unsigned desc,unsigned tid,const uint32_t *info,uint64_t now)
{
 if(!s->packet_id)return;s->ring=ring;s->desc_id=desc;s->tid=tid;s->submit_ns=now;s->stage=QWZ_TX_SUBMIT;
 memcpy(s->tcl_info,info,sizeof(s->tcl_info));record(t,s);
}
void qwzmac_tx_trace_complete(struct qwzmac_tx_trace *t,struct qwzmac_tx_stamp *s,
 const struct hal_tx_status *hw,uint64_t now,unsigned dma)
{
 if(!s->packet_id)return;s->stage=QWZ_TX_COMPLETE;s->complete_ns=now;s->source=hw->buf_rel_source;
 s->hw_peer=hw->peer_id;s->hw_tid=hw->tid;s->hw_flags=hw->flags;
 s->status=hw->status;s->tries=hw->try_cnt;s->ppdu_id=hw->ppdu_id;s->rate_stats=hw->rate_stats;
 s->first_msdu=!!(hw->flags&HAL_TX_STATUS_FLAGS_FIRST_MSDU);s->integrity|=dma;record(t,s);
 memset(s,0,sizeof(*s));
}
void qwzmac_tx_trace_failure(struct qwzmac_tx_trace *t,struct qwzmac_tx_stamp *s,unsigned error)
{ if(!s->packet_id)return;s->error=error;s->reserved=s->stage;s->stage=QWZ_TX_FAILED;record(t,s); }
void qwzmac_tx_trace_read_page(const struct qwzmac_tx_trace *t,uint64_t after,
 struct qwzmac_tx_trace_page *p,uint64_t now)
{
 memset(p,0,sizeof(*p));p->version=QWZMAC_TX_TRACE_VERSION;p->size=sizeof(*p);p->enabled=t->enabled;p->capacity=QWZMAC_TX_TRACE_CAPACITY;
 p->sample_ns=now;p->packets=t->packets;p->events=t->events;p->encap_checks=t->encap_checks;p->encap_mismatches=t->encap_mismatches;p->parse_failures=t->parse_failures;
 p->newest_event=t->events;p->oldest_event=t->events>QWZMAC_TX_TRACE_CAPACITY?t->events-QWZMAC_TX_TRACE_CAPACITY+1:(t->events?1:0);
 p->next_event=after;if(after>=t->events)return;
 uint64_t first=after+1;if(first<p->oldest_event){p->missed_events=p->oldest_event-first;first=p->oldest_event;}
 for(uint64_t id=first;id<=t->events && p->count<QWZMAC_TX_TRACE_PAGE;++id){p->records[p->count++]=t->ring[(id-1)%QWZMAC_TX_TRACE_CAPACITY];p->next_event=id;}
}
int qwzmac_qwz_tx_trace(void *dev,uint64_t after,struct qwzmac_tx_trace_page *p)
{
 struct qwzmac_dev *qd=dev;if(!qd || !qd->attached || !qd->dev)return ENXIO;
 qwzmac_spl_lock();qwzmac_tx_trace_read_page(&((struct qwx_softc *)qd->dev)->tx_trace,after,p,getnsecuptime());qwzmac_spl_unlock();return 0;
}
