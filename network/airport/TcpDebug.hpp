/* Bounded test-traffic observations. No payload retained. GPL-2.0-only. */
#ifndef NFA_TCP_DEBUG_HPP
#define NFA_TCP_DEBUG_HPP
#include <stdint.h>
#include <stddef.h>
namespace NfaTcp {
constexpr unsigned Version=1, MaxFlows=16, MaxEvents=64, Stages=3;
enum Stage { TxAccepted, RxBridge, RxHandoff };
enum Reason { BadIp=1, BadTcp=2, SeqOverlap=4, AckBackwards=8, Gap=16, CopyMismatch=32 };
struct Packet {
 uint32_t local_ip, seq, ack, tsval, tsecr, sack_left, sack_right, header_hash;
 uint16_t local_port, peer_port, payload, window, ip_id;
 uint8_t flags, sacks, direction, ip_bad, tcp_bad, options_bad, has_timestamp, reserved;
};
struct Direction {
 uint64_t packets, bytes, pure_acks, data_packets, ip_bad, tcp_bad, options_bad;
 uint64_t sack_packets, zero_windows, timestamp_packets;
 uint64_t seq_overlaps, seq_forward_gaps, repeated_acks, ack_backwards;
 uint64_t first_ns, last_ns, max_gap_ns, gap_hist[6];
 uint32_t high_seq, last_seq, last_ack, last_tsval, last_tsecr;
 uint16_t last_window, reserved;
 uint8_t have_seq, have_ack, reserved2[6];
};
struct Flow {
 uint32_t local_ip; uint16_t local_port, peer_port;
 uint64_t generation;
 Direction stage[Stages];
};
struct Event {
 uint64_t time_ns;
 uint32_t flow, stage, reason, seq, ack, payload, window, sacks;
 uint32_t tsval, tsecr, sack_left, sack_right, header_hash, reserved;
 uint64_t generation;
};
struct Snapshot {
 uint32_t version, size, peer_ip, peer_port, flows_used, event_next, event_count, reserved;
 uint64_t sample_ns, observed[Stages], malformed[Stages], fragmented[Stages], filtered[Stages];
 uint64_t flow_evictions, flows_created, copy_checks, copy_mismatches, copy_read_errors;
 uint64_t tx_csum_requests, tx_tso_requests, tx_metadata_errors;
 uint32_t tx_csum_flags_or, tx_tso_flags_or, tx_last_mss, reserved2;
 uint64_t rx_call_hist[6], rx_call_max_ns, tx_call_hist[6], tx_call_max_ns;
 Flow flows[MaxFlows]; Event events[MaxEvents];
};
inline uint16_t be16(const uint8_t *p) { return uint16_t((uint16_t(p[0])<<8)|p[1]); }
inline uint32_t be32(const uint8_t *p) { return (uint32_t(be16(p))<<16)|be16(p+2); }
inline uint32_t sum(const uint8_t *p,size_t n) {
 uint32_t v=0;for(size_t i=0;i+1<n;i+=2)v+=be16(p+i);
 if(n&1)v+=uint32_t(p[n-1])<<8;return v;
}
inline bool validSum(uint32_t v) { v=(v&65535)+(v>>16);v=(v&65535)+(v>>16);return v==65535; }
/* 0 ignored, 1 parsed, -1 malformed matching IPv4 TCP, -2 fragmented.
 * Only complete IPv4/TCP test packets are checksummed, never offload metadata.
 * Bounds precede every access; VLAN (up to two tags), options and odd lengths. */
inline int parse(const void *bytes,size_t length,uint32_t peer,unsigned port,Packet &p) {
 if(!bytes || length<14)return 0;
 auto b=static_cast<const uint8_t *>(bytes);size_t off=14;uint16_t type=be16(b+12);
 for(unsigned i=0;i<2 && (type==0x8100 || type==0x88a8);++i) {
  if(length<off+4)return 0;type=be16(b+off+2);off+=4;
 }
 if(type!=0x0800 || length<off+20)return 0;
 auto ip=b+off;size_t avail=length-off;
 if((ip[0]>>4)!=4 || ip[9]!=6)return 0;
 uint32_t src=be32(ip+12),dst=be32(ip+16);
 if(src!=peer && dst!=peer)return 0;
 size_t ih=(ip[0]&15)*4,total=be16(ip+2);
 if(ih<20 || total<ih || ih>avail || total>avail)return -1;
 if(be16(ip+6)&0x3fff)return -2;
 if(total<ih+20)return -1;
 auto tcp=ip+ih;size_t n=total-ih,th=(tcp[12]>>4)*4;
 unsigned sp=be16(tcp),dp=be16(tcp+2);
 if((src==peer ? sp : dp)!=port)return 0;
 if(th<20 || th>n)return -1;
 p={};p.direction=src==peer;p.local_ip=p.direction ? dst:src;
 p.local_port=uint16_t(p.direction ? dp:sp);p.peer_port=uint16_t(port);
 p.seq=be32(tcp+4);p.ack=be32(tcp+8);p.flags=tcp[13];p.window=be16(tcp+14);
 p.ip_id=be16(ip+4);p.payload=uint16_t(n-th);
 p.ip_bad=!validSum(sum(ip,ih));
 p.tcp_bad=!validSum(sum(ip+12,8)+6+uint32_t(n)+sum(tcp,n));
 uint32_t hash=2166136261U;
 for(size_t i=0;i<th;++i)hash=(hash^tcp[i])*16777619U;p.header_hash=hash;
 for(size_t i=20;i<th;) {
  unsigned kind=tcp[i];if(!kind)break;if(kind==1){++i;continue;}
  if(i+1>=th || tcp[i+1]<2 || i+tcp[i+1]>th){p.options_bad=1;break;}
  unsigned len=tcp[i+1];
  if(kind==8) {
   if(len!=10)p.options_bad=1;
   else {p.has_timestamp=1;p.tsval=be32(tcp+i+2);p.tsecr=be32(tcp+i+6);}
  } else if(kind==5) {
   if(len<10 || ((len-2)%8))p.options_bad=1;
   else {p.sacks=uint8_t((len-2)/8);p.sack_left=be32(tcp+i+2);p.sack_right=be32(tcp+i+6);}
  }
  i+=len;
 }
 return 1;
}
inline unsigned bucket(uint64_t ns) {
 const uint64_t limits[]={100000,1000000,4000000,16000000,64000000};
 unsigned i=0;while(i<5 && ns>=limits[i])++i;return i;
}
inline void duration(uint64_t *hist,uint64_t &maximum,uint64_t ns) {
 ++hist[bucket(ns)];if(ns>maximum)maximum=ns;
}
inline void event(Snapshot &s,unsigned f,unsigned stage,unsigned reason,const Packet &p,uint64_t now) {
 /* Preserve first 16 anomalies, then rotate the remaining 48 slots. */
 unsigned slot=s.event_count<16 ? s.event_count : 16+(s.event_next++%48);
 s.events[slot]={now,f,stage,reason,p.seq,p.ack,p.payload,p.window,p.sacks,p.tsval,p.tsecr,p.sack_left,p.sack_right,p.header_hash,0,s.flows[f].generation};
 if(s.event_count<MaxEvents)++s.event_count;
}
inline void observe(Snapshot &s,unsigned stage,const Packet &p,uint64_t now) {
 unsigned i=0;
 for(;i<s.flows_used;++i)if(s.flows[i].local_ip==p.local_ip && s.flows[i].local_port==p.local_port && s.flows[i].peer_port==p.peer_port)break;
 if(i==s.flows_used) {
  if(i==MaxFlows) {
   uint64_t oldest=~uint64_t(0);i=0;
   for(unsigned j=0;j<MaxFlows;++j) {
    uint64_t last=0;for(unsigned k=0;k<Stages;++k)if(s.flows[j].stage[k].last_ns>last)last=s.flows[j].stage[k].last_ns;
    if(last<oldest){oldest=last;i=j;}
   }
   ++s.flow_evictions;
  } else ++s.flows_used;
  auto &f=s.flows[i];f={};f.local_ip=p.local_ip;f.local_port=p.local_port;f.peer_port=p.peer_port;f.generation=++s.flows_created;
 }
 auto &d=s.flows[i].stage[stage];unsigned reason=0;
 ++d.packets;d.bytes+=p.payload;d.data_packets+=p.payload!=0;
 d.pure_acks+=p.flags==0x10 && p.payload==0;
 d.ip_bad+=p.ip_bad;d.tcp_bad+=p.tcp_bad;d.options_bad+=p.options_bad;
 d.sack_packets+=p.sacks!=0;d.zero_windows+=p.window==0;d.timestamp_packets+=p.has_timestamp;
 if(p.ip_bad)reason|=BadIp;if(p.tcp_bad)reason|=BadTcp;
 if(d.last_ns && now>=d.last_ns) {
  uint64_t gap=now-d.last_ns;duration(d.gap_hist,d.max_gap_ns,gap);
  if(gap>=1000000000ULL)reason|=Gap;
 }
 if(!d.first_ns)d.first_ns=now;d.last_ns=now;
 /* SYN reinitializes sequence state for reused tuples; lifetime counters remain. */
 if(p.flags&2){d.have_seq=0;d.have_ack=0;}
 unsigned consumed=p.payload+!!(p.flags&2)+!!(p.flags&1);
 if(consumed) {
  uint32_t end=p.seq+consumed;
  if(d.have_seq) {
   if(int32_t(p.seq-d.high_seq)<0){++d.seq_overlaps;reason|=SeqOverlap;}
   else if(int32_t(p.seq-d.high_seq)>0)++d.seq_forward_gaps;
  }
  if(!d.have_seq || int32_t(end-d.high_seq)>0)d.high_seq=end;
  d.have_seq=1;
 }
 if(p.flags&0x10) {
  if(d.have_ack) {
   if(int32_t(p.ack-d.last_ack)<0){++d.ack_backwards;reason|=AckBackwards;}
   else if(p.ack==d.last_ack && p.window==d.last_window && p.payload==0 && p.flags==0x10)++d.repeated_acks;
  }
  d.last_ack=p.ack;d.have_ack=1;
 }
 d.last_seq=p.seq;d.last_window=p.window;d.last_tsval=p.tsval;d.last_tsecr=p.tsecr;
 if(reason)event(s,i,stage,reason,p,now);
}
}
#endif
