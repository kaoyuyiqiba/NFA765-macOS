/* Decode read-only native diagnostic snapshot. GPL-2.0-only. */
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include <cstdio>
#include <cstring>
#include "../airport/TcpDebug.hpp"
static void n(const char *key,uint64_t value) { std::printf("\"%s\":%llu,",key,(unsigned long long)value); }
static void array(const char *key,const uint64_t *v,unsigned count) {
 std::printf("\"%s\":[",key);for(unsigned i=0;i<count;++i)std::printf("%s%llu",i?",":"",(unsigned long long)v[i]);std::printf("],");
}
int main(int argc,char **argv) {
 NfaTcp::Snapshot s={};
 if(argc==3 && !std::strcmp(argv[1],"--snapshot")) {
  FILE *f=std::fopen(argv[2],"rb");
  if(!f){std::perror("snapshot");return 1;}
  bool complete=std::fread(&s,1,sizeof(s),f)==sizeof(s);int extra=std::fgetc(f);std::fclose(f);
  if(!complete || extra!=EOF){std::fprintf(stderr,"Snapshot length mismatch.\n");return 1;}
 } else {
 if(argc!=1){std::fprintf(stderr,"usage: nfatcp [--snapshot FILE]\n");return 2;}
 io_service_t service=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("QwzAirport"));
 if(!service){std::fprintf(stderr,"Native Wi-Fi service absent.\n");return 1;}
 CFTypeRef obj=IORegistryEntryCreateCFProperty(service,CFSTR("NfaTcpDebugSnapshot"),kCFAllocatorDefault,0);IOObjectRelease(service);
 if(!obj || CFGetTypeID(obj)!=CFDataGetTypeID() || CFDataGetLength((CFDataRef)obj)!=sizeof(NfaTcp::Snapshot)) {
  if(obj)CFRelease(obj);std::fprintf(stderr,"TCP Debug snapshot unavailable: requires paired 0.6.1, enabled NfaTcpDebug and associated beacons.\n");return 1;
 }
 std::memcpy(&s,CFDataGetBytePtr((CFDataRef)obj),sizeof(s));CFRelease(obj);
 }
 if(s.version!=NfaTcp::Version || s.size!=sizeof(s) || s.flows_used>NfaTcp::MaxFlows || s.event_count>NfaTcp::MaxEvents) {
  std::fprintf(stderr,"TCP diagnostic ABI mismatch.\n");return 1;
 }
 std::printf("{");
#define N(x) n(#x,s.x)
 N(version);N(size);N(sample_ns);N(peer_ip);N(peer_port);N(flows_created);N(flow_evictions);N(copy_checks);N(copy_mismatches);N(copy_read_errors);
 N(rx_call_max_ns);N(tx_call_max_ns);
 N(tx_csum_requests);N(tx_tso_requests);N(tx_metadata_errors);N(tx_csum_flags_or);N(tx_tso_flags_or);N(tx_last_mss);
#undef N
 array("observed",s.observed,3);array("malformed",s.malformed,3);array("fragmented",s.fragmented,3);array("filtered",s.filtered,3);
 array("rx_call_hist",s.rx_call_hist,6);array("tx_call_hist",s.tx_call_hist,6);
 std::printf("\"flows\":[");
 const char *stages[]={"tx_accepted","rx_bridge","rx_handoff"};
 for(unsigned i=0;i<s.flows_used;++i) {
  const auto &f=s.flows[i];std::printf("%s{",i?",":"");n("slot",i);n("generation",f.generation);n("local_ip",f.local_ip);n("local_port",f.local_port);n("peer_port",f.peer_port);
  for(unsigned j=0;j<NfaTcp::Stages;++j) {
   const auto &d=f.stage[j];std::printf("\"%s\":{",stages[j]);
#define D(x) n(#x,d.x)
   D(packets);D(bytes);D(pure_acks);D(data_packets);D(ip_bad);D(tcp_bad);D(options_bad);D(sack_packets);D(zero_windows);D(timestamp_packets);
   D(seq_overlaps);D(seq_forward_gaps);D(repeated_acks);D(ack_backwards);D(first_ns);D(last_ns);D(max_gap_ns);D(high_seq);D(last_seq);D(last_ack);D(last_window);D(last_tsval);D(last_tsecr);
#undef D
   std::printf("\"gap_hist\":[");for(unsigned k=0;k<6;++k)std::printf("%s%llu",k?",":"",(unsigned long long)d.gap_hist[k]);std::printf("]}%s",j+1==NfaTcp::Stages?"":",");
  }
  std::printf("}");
 }
 std::printf("],\"events\":[");
 for(unsigned i=0;i<s.event_count;++i) {
  const auto &e=s.events[i];std::printf("%s{",i?",":"");
#define E(x) n(#x,e.x)
  E(time_ns);E(flow);E(generation);E(stage);E(reason);E(seq);E(ack);E(payload);E(window);E(sacks);E(tsval);E(tsecr);E(sack_left);E(sack_right);
#undef E
  std::printf("\"header_hash\":%u}",e.header_hash);
 }
 std::printf("]}\n");return 0;
}
