/* Real native RX: failures must consume exactly once and remain observable. */
#include "../airport/DatapathDebug.hpp"
#include "../airport/TcpDebug.hpp"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <initializer_list>
using UInt32=uint32_t;
struct Packet {size_t size; unsigned char bytes[2318];};using mbuf_t=Packet *;
constexpr unsigned MBUF_DONTWAIT=0;
static unsigned allocated,freed,live,submitted,stats;
static bool fail_alloc,fail_copy;
static int mbuf_copyback(mbuf_t p,size_t off,size_t n,const void *b,unsigned) {
 if(fail_copy)return 1;assert(off+n<=sizeof(p->bytes));std::memcpy(p->bytes+off,b,n);return 0;
}
static void ifnet_stat_increment_in(void *,unsigned count,uint32_t,unsigned){stats+=count;}
struct QwzAirport {
 uint64_t tcpNow() const {return 1;} void tcpDuration(bool,uint64_t) {}
 bool tcpObserve(unsigned,const void *,size_t) {return false;}
 void tcpCompare(mbuf_t,const void *,size_t) {}
 void tcpTxMetadata(mbuf_t) {}

 NfaDatapath::Counters fDataDiag={};bool fNativeData=true;unsigned fNativeLinkUp=1;
 struct Sink {void *getIfnet(){return this;}void inputPacket(mbuf_t p,UInt32 n){assert(n==p->size);++submitted;++freed;--live;delete p;}} sink;
 Sink *fBsdIf=&sink;
 mbuf_t allocatePacket(UInt32 n){if(fail_alloc)return nullptr;++allocated;++live;return new Packet{n,{}};}
 void freePacket(mbuf_t p){++freed;--live;delete p;}
 static void frontInput(void *,const void *,size_t);
};
#include "../build/test/airport_rx_impl.cpp"
int main(){
 using namespace NfaDatapath;QwzAirport c;unsigned char b[2319]={};
 for(unsigned n:{14u,1500u,2318u})c.frontInput(&c,b,n);
 assert(submitted==3 && stats==3 && !live);
 for(unsigned n:{0u,13u,2319u})c.frontInput(&c,b,n);
 c.frontInput(&c,nullptr,64);assert(c.fDataDiag.get(RxLength)==4);
 fail_alloc=true;c.frontInput(&c,b,64);fail_alloc=false;assert(c.fDataDiag.get(RxAlloc)==1);
 fail_copy=true;c.frontInput(&c,b,64);fail_copy=false;assert(c.fDataDiag.get(RxCopy)==1);
 c.fNativeLinkUp=0;c.frontInput(&c,b,64);c.fNativeLinkUp=1;
 c.fNativeData=false;c.frontInput(&c,b,64);c.fNativeData=true;
 c.fBsdIf=nullptr;c.frontInput(&c,b,64);assert(c.fDataDiag.get(RxDown)==3);
 assert(submitted==3 && allocated==4 && freed==4 && !live);
 std::puts("airport RX layer/allocation/copy/lifecycle/ownership tests: OK");
}
