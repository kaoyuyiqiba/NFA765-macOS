/* Real production output: packet remains live across EAGAIN; only consumed
 * packets are released. The framework queue is an explicit test boundary. */
#include "../airport/DatapathDebug.hpp"
#include "../airport/TcpDebug.hpp"
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <initializer_list>
using UInt32=uint32_t;
enum { QWZ_AIRPORT_EV_RADIO=1,QWZ_AIRPORT_EV_BEACON=2,QWZ_AIRPORT_EV_TX_READY=3 };
constexpr unsigned kIOReturnOutputSuccess=0,kIOReturnOutputDropped=1,kIOReturnOutputStall=0x102;
struct Packet { size_t size; unsigned char bytes[2319]; };
using mbuf_t=Packet *;
static unsigned freed,allocated,copied,sent,live;
static bool fail_alloc,fail_copy,fail_queue;
static int backend_error;
static size_t mbuf_pkthdr_len(mbuf_t p) { return p->size; }
static void *IOMalloc(size_t n) { if(fail_alloc)return nullptr;++allocated;return std::malloc(n); }
static void IOFree(void *p,size_t) { std::free(p); }
static int mbuf_copydata(mbuf_t p,size_t off,size_t n,void *b)
{ ++copied;if(fail_copy)return EINVAL;assert(off+n<=p->size);std::memcpy(b,p->bytes+off,n);return 0; }
struct IOOutputQueue { virtual ~IOOutputQueue()=default; };
struct QwzAirport;
struct IOBasicOutputQueue : IOOutputQueue {
 static constexpr unsigned kServiceAsync=1;
 unsigned services=0;void service(unsigned options){assert(options==kServiceAsync);++services;}
 unsigned capacity=0,refs=1,stops=0,flushes=0;mbuf_t pending=nullptr;
 static IOBasicOutputQueue *withTarget(QwzAirport *,unsigned capacity) {
  if(fail_queue)return nullptr;
  auto q=new IOBasicOutputQueue;q->capacity=capacity;return q;
 }
 void retain(){++refs;}
 void stop(){++stops;}
 void flush(){++flushes;if(pending){--live;++freed;delete pending;pending=nullptr;}}
 void release(){if(!--refs)delete this;}
};
struct QwzAirport {
 uint64_t tcpNow() const {return 1;} void tcpDuration(bool,uint64_t) {}
 bool tcpObserve(unsigned,const void *,size_t) {return false;}
 void tcpCompare(mbuf_t,const void *,size_t) {}
 void tcpTxMetadata(mbuf_t) {}

 bool fNativeData=true;unsigned fNativeLinkUp=1,fLifecycle=3;
 enum { Started=1,BSDAttached=2,Stopping=4 };
 int fRadioState=0;struct NetIf {void beaconReceived(){}} netif;NetIf *fNetIf=&netif;
 void scheduleRadio(){}
 static void frontEvent(void *,int,const void *,size_t);
 IOBasicOutputQueue *fTxQueue=nullptr;
 NfaDatapath::Counters fDataDiag={}; unsigned fTxCapacity=1024; void publishDebug() {}
 struct { void *dev=nullptr;int (*output)(void *,const void *,size_t); } fDrv;
 QwzAirport(){fDrv.output=[](void *,const void *,size_t){++sent;return backend_error;};}
 void freePacket(mbuf_t p){++freed;--live;delete p;}
 IOOutputQueue *createOutputQueue();void stopTxQueue();UInt32 outputPacket(mbuf_t,void *);
};
#include "../build/test/airport_tx_impl.cpp"
static mbuf_t packet(size_t n=64) {++live;auto p=new Packet{};p->size=n;return p;}
int main()
{
 QwzAirport ctl;
 assert(ctl.createOutputQueue()!=nullptr && ctl.fTxQueue->capacity==1024 && ctl.fTxQueue->refs==2);
 assert(ctl.outputPacket(nullptr,nullptr)==kIOReturnOutputDropped);
 auto m=packet();backend_error=EAGAIN;
 for(unsigned i=0;i<100;++i){assert(ctl.outputPacket(m,nullptr)==kIOReturnOutputStall);assert(live==1 && freed==0);}
 assert(sent==100 && allocated==100);
 backend_error=0;assert(ctl.outputPacket(m,nullptr)==kIOReturnOutputSuccess && live==0 && freed==1);
 for(int error:{ENOBUFS,ENETDOWN,EINVAL,EIO}) {
  backend_error=error;assert(ctl.outputPacket(packet(),nullptr)==kIOReturnOutputDropped && live==0);
 }
 backend_error=0;unsigned prior=sent;
 fail_alloc=true;assert(ctl.outputPacket(packet(),nullptr)==kIOReturnOutputDropped && live==0);fail_alloc=false;
 fail_copy=true;assert(ctl.outputPacket(packet(),nullptr)==kIOReturnOutputDropped && live==0);fail_copy=false;
 assert(sent==prior);
 for(unsigned n:{0u,13u,2319u})assert(ctl.outputPacket(packet(n),nullptr)==kIOReturnOutputDropped && live==0);
 ctl.fNativeLinkUp=0;assert(ctl.outputPacket(packet(),nullptr)==kIOReturnOutputDropped && live==0);
 ctl.fNativeLinkUp=1;ctl.fLifecycle|=QwzAirport::Stopping;
 assert(ctl.outputPacket(packet(),nullptr)==kIOReturnOutputDropped && live==0);
 ctl.fLifecycle=3;backend_error=EAGAIN;m=packet();
 assert(ctl.outputPacket(m,nullptr)==kIOReturnOutputStall && live==1);
 ctl.fTxQueue->pending=m;ctl.stopTxQueue();
 assert(live==0 && ctl.fTxQueue->stops==1 && ctl.fTxQueue->flushes==1);
 ctl.stopTxQueue();assert(live==0); /* repeated cleanup */
 unsigned before=ctl.fTxQueue->services;
 ctl.frontEvent(&ctl,QWZ_AIRPORT_EV_TX_READY,nullptr,0);assert(ctl.fTxQueue->services==before+1);
 ctl.fLifecycle|=QwzAirport::Stopping;ctl.frontEvent(&ctl,QWZ_AIRPORT_EV_TX_READY,nullptr,0);
 assert(ctl.fTxQueue->services==before+1);
 ctl.fLifecycle=QwzAirport::Started;ctl.frontEvent(&ctl,QWZ_AIRPORT_EV_TX_READY,nullptr,0);
 assert(ctl.fTxQueue->services==before+1);
 ctl.fLifecycle=3;ctl.fNativeLinkUp=0;ctl.frontEvent(&ctl,QWZ_AIRPORT_EV_TX_READY,nullptr,0);
 assert(ctl.fTxQueue->services==before+1);
 ctl.fTxQueue->release();ctl.fTxQueue->release();ctl.fTxQueue=nullptr;ctl.stopTxQueue();
 fail_queue=true;assert(ctl.createOutputQueue()==nullptr && !ctl.fTxQueue);
 using namespace NfaDatapath;
 assert(ctl.fDataDiag.get(TxRetry)==101);
 assert(ctl.fDataDiag.get(TxAccepted)==1);
 assert(ctl.fDataDiag.get(TxAlloc)==1 && ctl.fDataDiag.get(TxCopy)==1);
 assert(ctl.fDataDiag.get(TxLength)==3 && ctl.fDataDiag.get(TxDown)==2);
 assert(capacity(0)==256 && capacity(63)==256 && capacity(64)==64);
 assert(capacity(1024)==1024 && capacity(4096)==4096 && capacity(4097)==256);
 std::puts("airport TX ownership/congestion/drop/OOM/stop tests: OK");
}
