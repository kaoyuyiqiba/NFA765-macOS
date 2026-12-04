#include "../airport/TcpDebug.hpp"
#include <vector>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
using namespace NfaTcp;
static void put16(uint8_t *p,unsigned n){p[0]=n>>8;p[1]=n;}
static void put32(uint8_t *p,uint32_t n){put16(p,n>>16);put16(p+2,n);}
static unsigned checksum(uint32_t v){v=(v&65535)+(v>>16);v=(v&65535)+(v>>16);return (~v)&65535;}
static std::vector<uint8_t> frame(bool rx,unsigned payload=0,unsigned options=0) {
 std::vector<uint8_t> b(54+payload+options);put16(b.data()+12,0x0800);
 auto ip=b.data()+14,tcp=ip+20;ip[0]=0x45;ip[9]=6;put16(ip+2,b.size()-14);
 put32(ip+12,rx?0xc0a832f0:0xc0a8329d);put32(ip+16,rx?0xc0a8329d:0xc0a832f0);
 put16(tcp,rx?5201:49152);put16(tcp+2,rx?49152:5201);put32(tcp+4,100);put32(tcp+8,200);
 tcp[12]=((20+options)/4)<<4;tcp[13]=0x10;put16(tcp+14,2048);
 for(unsigned i=0;i<payload;++i)tcp[20+options+i]=i*7;
 if(options==12){tcp[20]=1;tcp[21]=1;tcp[22]=8;tcp[23]=10;put32(tcp+24,1234);put32(tcp+28,5678);}
 if(options==24){tcp[20]=1;tcp[21]=1;tcp[22]=5;tcp[23]=18;put32(tcp+24,300);put32(tcp+28,400);put32(tcp+32,500);put32(tcp+36,600);}
 put16(ip+10,checksum(sum(ip,20)));put16(tcp+16,checksum(sum(ip+12,8)+6+b.size()-34+sum(tcp,b.size()-34)));
 return b;
}
int main(int argc,char **argv) {
 Packet p={};
 for(bool rx:{false,true})for(unsigned payload:{0,1,2,3,1448})for(unsigned opts:{0,12,24}) {
  auto b=frame(rx,payload,opts);assert(parse(b.data(),b.size(),0xc0a832f0,5201,p)==1);
  assert(!p.ip_bad && !p.tcp_bad && !p.options_bad && p.payload==payload && p.direction==rx && p.local_port==49152);
  if(opts==12)assert(p.has_timestamp && p.tsval==1234 && p.tsecr==5678);
  if(opts==24)assert(p.sacks==2 && p.sack_left==300 && p.sack_right==400);
  if(payload){b.back()^=1;assert(parse(b.data(),b.size(),0xc0a832f0,5201,p)==1 && p.tcp_bad);}
  for(size_t n=0;n<b.size();++n)assert(parse(b.data(),n,0xc0a832f0,5201,p)!=1);
 }
 auto b=frame(true,0,12);b[14+20+23]=1;assert(parse(b.data(),b.size(),0xc0a832f0,5201,p)==1 && p.options_bad);
 b=frame(true);put16(b.data()+20,0x2000);assert(parse(b.data(),b.size(),0xc0a832f0,5201,p)==-2);
 b=frame(true);b.insert(b.begin()+14,4,0);put16(b.data()+12,0x8100);put16(b.data()+16,0x0800);
 assert(parse(b.data(),b.size(),0xc0a832f0,5201,p)==1 && !p.tcp_bad);
 b=frame(true);assert(parse(b.data(),b.size(),0xc0a832f1,5201,p)==0);assert(parse(b.data(),b.size(),0xc0a832f0,5202,p)==0);
 Snapshot s={};p={};p.local_port=1;p.local_ip=1;p.peer_port=5201;p.flags=0x10;p.seq=0xfffffff0;p.payload=32;p.ack=100;
 observe(s,0,p,1);p.seq=0x10;observe(s,0,p,2);assert(s.flows[0].stage[0].seq_overlaps==0 && s.flows[0].stage[0].high_seq==0x30);
 p.seq=0;observe(s,0,p,3);assert(s.flows[0].stage[0].seq_overlaps==1);
 p.payload=0;p.ack=99;observe(s,1,p,4);p.ack=98;observe(s,1,p,5);observe(s,1,p,6);
 assert(s.flows[0].stage[1].ack_backwards==1 && s.flows[0].stage[1].repeated_acks==1);
 for(unsigned i=0;i<100;++i){p.tcp_bad=1;observe(s,1,p,10+i);}
 assert(s.event_count==64 && s.events[0].time_ns==3);
 for(unsigned i=2;i<40;++i){p.local_port=i;observe(s,0,p,1000+i);}
 assert(s.flows_used==16 && s.flows_created==39 && s.flow_evictions==23);
 assert(s.flows[0].generation>1);
 std::mt19937 random(765);
 for(unsigned i=0;i<30000;++i) {
  size_t n=random()%2400;std::vector<uint8_t> fuzz(n);for(auto &x:fuzz)x=random();
  if(n>=54 && i%2==0){put16(fuzz.data()+12,0x0800);fuzz[14]=0x40|(random()%16);fuzz[23]=6;put32(fuzz.data()+26,0xc0a832f0);}
  parse(fuzz.data(),fuzz.size(),0xc0a832f0,5201,p);
 }
 if(argc==2){s.version=Version;s.size=sizeof(s);FILE *out=std::fopen(argv[1],"wb");assert(out);assert(std::fwrite(&s,1,sizeof(s),out)==sizeof(s));std::fclose(out);}
 std::printf("TCP diagnostics checksum/options/truncation/sequence-wrap/LRU/bounded-events/fuzz tests: OK; snapshot=%zu bytes\n",sizeof(Snapshot));
}
