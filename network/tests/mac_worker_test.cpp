#include "../airport/Join.hpp"
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <functional>
using IOReturn=int;using OSObject=void;using thread_call_param_t=void *;
enum { kIOReturnSuccess=0,kIOReturnError=1,kIOReturnAborted=2,
 kIOReturnBadArgument=3,kIOReturnNotReady=4,kIOReturnBusy=5 };
using UInt32=uint32_t;
struct ether_addr {uint8_t octet[6];};
constexpr unsigned kSecondScale=1000,kMillisecondScale=1;
static uint64_t now=1;
static uint64_t mach_absolute_time(){return now;}
static void clock_interval_to_deadline(unsigned a,unsigned b,uint64_t *v){*v=now+a*b;}
using IOLock=std::mutex;
static void IOLockLock(IOLock *p){p->lock();}
static void IOLockUnlock(IOLock *p){p->unlock();}
static void *IOMalloc(size_t n){return std::malloc(n);}
static void IOFree(void *p,size_t){std::free(p);}
static unsigned arms;
static void nfa_airport_call_enter(void *){++arms;}
static void nfa_airport_call_enter_delayed(void *,uint64_t){++arms;}
#define ALOG(...) ((void)0)
struct Driver {
 void *dev=nullptr;
 std::function<int(void *,const uint8_t *)> set_mac;
 std::function<int(void *,qwzmac_native_join *)> join;
 std::function<int(void *)> leave;
 std::function<int(void *,qwzmac_native_status *)> join_status;
 std::function<int(void *,const qwzmac_scan_request *,uint32_t *)> scan_start;
 std::function<int(void *,uint32_t)> scan_poll;
};
struct Gate {
 using Action=IOReturn (*)(OSObject *,void *,void *,void *,void *);
 IOReturn runAction(Action action,void *a,void *b,void *c){return action(nullptr,a,b,c,nullptr);}
};
struct QwzAirportInterface;
struct Controller {
 unsigned fLifecycle=0;enum {Stopping=1};bool fNativeData=true;
 QwzAirportInterface *fNetIf=nullptr;
 uint8_t fMac[6]={0x38,1,2,3,4,5};
 static IOReturn macCommand(OSObject *,void *,void *,void *,void *);
 IOReturn setHardwareAddress(const void *p,UInt32 n){return macCommand(this,const_cast<void *>(p),reinterpret_cast<void *>(static_cast<uintptr_t>(n)),nullptr,nullptr);}
 Driver drv;Gate g;uint8_t (&mac)[6]=fMac;bool fail_publish=false;
 Driver *driver(){return &drv;}Gate *gate(){return &g;}
 void macAddress(uint8_t *out){memcpy(out,mac,6);}
 IOReturn publishMacAddress(const uint8_t *p){if(fail_publish)return 1;memcpy(mac,p,6);return 0;}
 template<class... T>void setProperty(T...){ }
};
struct QwzAirportInterface {
 Controller *fCtl;IOLock lock,*fJoinLock=&lock;void *fJoinTc=this;
 bool fJoinStopping=false,fMacPending=false,fMacApplying=false,fJoinPending=false,fMacScanRequired=false;
 int fMacError=0;uint8_t fMacAddress[6]={};
 enum {JoinIdle,JoinApply,JoinPoll,JoinLeave,JoinRescan};
 int fJoinOperation=JoinIdle;uint32_t fJoinSerial=0,fJoinScanTicket=0;
 uint64_t fJoinDeadline=30000;qwzmac_native_join fJoinRequest={};
 struct JoinBatch {uint32_t serial;int operation,error;qwzmac_native_status *status;uint32_t scanTicket;};
 unsigned disconnected=0,finished=0;
 void finishScan(int){}
 void finishJoin(int){++finished;fJoinPending=false;}
 void disconnectJoin(){++disconnected;}
 bool macBusy();bool macPendingAddress(const uint8_t *);void queueMacAddress(const uint8_t *);
 void scheduleJoin(unsigned,uint32_t);
 static void joinTc(thread_call_param_t,thread_call_param_t);
 static IOReturn joinCommand(OSObject *,void *,void *,void *,void *);
 IOReturn setMacAddress(ether_addr &);
};
#define QwzAirport Controller
#include "../build/test/mac_worker_impl.cpp"
#undef QwzAirport
int main()
{
 const uint8_t private_mac[6]={2,6,7,8,9,10};
 for(unsigned mode=0;mode<5;++mode) {
  Controller c;QwzAirportInterface n;n.fCtl=&c;
  unsigned applied=0,joined=0;
  c.fail_publish=mode==2;
  c.drv.set_mac=[&](void *,const uint8_t *mac){
   ++applied;assert(n.macBusy());assert(!memcmp(c.mac,"\x38\1\2\3\4\5",6));
   if(mode==3)n.fJoinStopping=true;
   // A join queued during the slow hardware operation remains pending.
   n.fJoinPending=true;n.fJoinOperation=QwzAirportInterface::JoinApply;
   n.fJoinRequest.secured=mode==4?2:1;return mode==1?EIO:0;
  };
  c.drv.join=[&](void *,qwzmac_native_join *){++joined;assert(!n.macBusy());assert(!memcmp(c.mac,private_mac,6));return 0;};
  n.queueMacAddress(private_mac);assert(n.macBusy());
  assert(n.macPendingAddress(private_mac) && !n.macPendingAddress(c.mac));
  QwzAirportInterface::joinTc(&n,nullptr);
  assert(!n.macBusy() || mode==3);assert(!joined);
  if(mode==0) {
   assert(!n.fMacError && n.fMacScanRequired && applied==1);
   QwzAirportInterface::joinTc(&n,nullptr);assert(joined==1);
  } else if(mode==4) {
   assert(!n.fMacError && n.fJoinOperation==QwzAirportInterface::JoinRescan);
   assert(n.fJoinRequest.secured==2 && !joined);
  } else {
   assert(n.fMacError==EIO);assert(!memcmp(c.mac,"\x38\1\2\3\4\5",6));
   assert(applied==(mode==1?1u:2u));
   if(mode!=3)assert(n.fJoinOperation==QwzAirportInterface::JoinLeave);
  }
 }
 // A fresh 6 GHz passive scan must finish before using a new MAC's identity.
 Controller c;QwzAirportInterface n;n.fCtl=&c;n.fJoinPending=true;
 n.fJoinOperation=QwzAirportInterface::JoinRescan;n.fMacScanRequired=true;
 n.fJoinRequest.secured=2;n.fJoinRequest.frequency_mhz=6135;
 n.fJoinRequest.password_len=6;memcpy(n.fJoinRequest.password,"secret",6);
 unsigned starts=0,polls=0,joins=0;
 c.drv.scan_start=[&](void *,const qwzmac_scan_request *r,uint32_t *ticket){
  assert(r->restricted && r->channels6[37/8]==(1u<<(37%8)));
  if(!starts++)return EBUSY;*ticket=7;return 0;
 };
 c.drv.scan_poll=[&](void *,uint32_t ticket){assert(ticket==7);return ++polls==1?EINPROGRESS:0;};
 c.drv.join=[&](void *,qwzmac_native_join *r){assert(r->password_len==6);++joins;return 0;};
 for(unsigned i=0;i<4;++i){QwzAirportInterface::joinTc(&n,nullptr);assert(!joins && n.fJoinRequest.password_len==6);}
 assert(n.fJoinOperation==QwzAirportInterface::JoinApply && !n.fMacScanRequired);
 QwzAirportInterface::joinTc(&n,nullptr);assert(joins==1 && !n.fJoinRequest.password_len);
 n.fJoinOperation=QwzAirportInterface::JoinRescan;n.fJoinPending=true;
 now=30001;QwzAirportInterface::joinTc(&n,nullptr);
 assert(n.fJoinOperation==QwzAirportInterface::JoinLeave && !n.fJoinPending);
 now=1;
 // System-driven rotations: exercise the actual native entry and gated
 // controller, including mid-auth replacement and duplicate callbacks.
 Controller rotation;QwzAirportInterface iface;iface.fCtl=&rotation;rotation.fNetIf=&iface;
 unsigned changes=0,leaves=0;
 rotation.drv.set_mac=[&](void *,const uint8_t *){++changes;return 0;};
 rotation.drv.leave=[&](void *){++leaves;return 0;};
 ether_addr addresses[]={{{2,1,2,3,4,1}},{{6,1,2,3,4,2}},{{10,1,2,3,4,3}},{{0x38,1,2,3,4,5}}};
 for(auto &address:addresses) {
  iface.fJoinPending=true;iface.fJoinOperation=QwzAirportInterface::JoinApply;
  iface.fJoinRequest.password_len=6;memcpy(iface.fJoinRequest.password,"secret",6);
  unsigned serial=iface.fJoinSerial;
  assert(iface.setMacAddress(address)==0);
  assert(iface.fJoinSerial==serial+1 && !iface.fJoinPending && !iface.fJoinRequest.password_len);
  assert(iface.macBusy() && iface.setMacAddress(address)==0);
  ether_addr other={{14,9,8,7,6,5}};
  assert(iface.setMacAddress(other)==kIOReturnBusy);
  QwzAirportInterface::joinTc(&iface,nullptr);
  assert(!memcmp(rotation.mac,address.octet,6) && !iface.macBusy());
  unsigned applied=changes;
  assert(iface.setMacAddress(address)==0 && changes==applied);
  // The canceled old serial must not publish or schedule a stale completion.
  QwzAirportInterface::JoinBatch stale={serial,QwzAirportInterface::JoinApply,0,nullptr,0};
  assert(QwzAirportInterface::joinCommand(nullptr,&iface,(void *)4,&stale,nullptr)==kIOReturnAborted);
 }
 assert(changes==4 && !leaves);
 ether_addr invalid={{1,0,0,0,0,0}};
 assert(iface.setMacAddress(invalid)==kIOReturnBadArgument && changes==4);
 iface.fJoinStopping=true;
 assert(iface.setMacAddress(addresses[0])==kIOReturnBusy);
 std::puts("production MAC worker: serialization/rollback/stop/6GHz rescan/deadline OK");
 std::puts("native rotating MAC: multiple identities/mid-auth cancellation/duplicates/busy/stale serials/factory restore OK");
}
