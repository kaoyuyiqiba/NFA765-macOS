/* JSON page decoder shared by live and offline CLI paths. GPL-2.0-only. */
#ifndef NFA_TXTRACE_JSON_H
#define NFA_TXTRACE_JSON_H
#include "../compat/include/qwzmac/tx_trace.h"
_Static_assert(sizeof(struct qwzmac_tx_trace_page)<4096,"inline IOKit output");
static int txtrace_print(const struct qwzmac_tx_trace_page *p,size_t size)
{
 if(size!=sizeof(*p) || p->size!=sizeof(*p) || p->version!=QWZMAC_TX_TRACE_VERSION ||
    p->count>QWZMAC_TX_TRACE_PAGE || p->capacity!=QWZMAC_TX_TRACE_CAPACITY){fprintf(stderr,"TX trace ABI/size rejected\n");return 1;}
#define U(k) printf("\"" #k "\":%" PRIu64 ",",(uint64_t)p->k)
 printf("{\"version\":%u,\"size\":%u,\"enabled\":%u,\"capacity\":%u,\"count\":%u,",p->version,p->size,p->enabled,p->capacity,p->count);
 U(sample_ns);U(oldest_event);U(newest_event);U(next_event);U(missed_events);U(packets);U(events);U(encap_checks);U(encap_mismatches);U(parse_failures);
#undef U
 printf("\"records\":[");
 for(unsigned i=0;i<p->count;++i){const struct qwzmac_tx_event *e=&p->records[i];const struct qwzmac_tx_stamp *s=&e->packet;
  if(i)putchar(',');printf("{\"event_id\":%" PRIu64 ",",e->event_id);
#define U(k) printf("\"" #k "\":%" PRIu64 ",",(uint64_t)s->k)
  U(packet_id);U(dequeue_ns);U(submit_ns);U(complete_ns);U(l3_hash_pre);U(l3_hash_post);
  U(local_ip);U(peer_ip);U(seq);U(ack);U(tsval);U(tsecr);U(desc_id);U(ppdu_id);U(rate_stats);
  U(integrity);U(error);U(local_port);U(peer_port);U(ip_id);U(ip_len);U(payload);U(seq80211);U(fc);
  U(hw_peer);U(hw_tid);U(hw_flags);U(stage);U(tid);U(ring);U(source);U(status);U(tries);U(first_msdu);U(reserved);
#undef U
  printf("\"tcl_info\":[%u,%u,%u,%u,%u]}",s->tcl_info[0],s->tcl_info[1],s->tcl_info[2],s->tcl_info[3],s->tcl_info[4]);
 }printf("]}\n");fflush(stdout);return 0;
}
#endif
