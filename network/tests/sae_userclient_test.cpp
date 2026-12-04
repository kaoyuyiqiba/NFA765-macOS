/* Actual production auth boundary, with host-side scheduling/IOKit substitutes.
 * Does not claim to validate macOS entitlement policy or kernel runtime ABI.
 */
#include "../auth/nfa_auth_mgmt.h"
#include "../compat/include/qwzmac/attach.h"
#include <cerrno>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <atomic>
using IOReturn=int;
using UInt32=uint32_t;
using task_t=void *;
using thread_call_param_t=void *;
using vm_size_t=size_t;
using IOLock=std::mutex;
static constexpr IOReturn kIOReturnSuccess=0, kIOReturnBadArgument=1,
 kIOReturnUnsupported=2, kIOReturnBusy=3, kIOReturnNotOpen=4,
 kIOReturnNotReady=5, kIOReturnAborted=6, kIOReturnTimeout=7,
 kIOReturnError=8, kIOReturnOffline=9, kIOReturnNotPrivileged=10;
static constexpr unsigned kIOClientPrivilegeLocalUser=1, kIOClientPrivilegeAdministrator=2;
static constexpr uint64_t kMillisecondScale=1000000;
static uint64_t clock_ms=100, scheduled;
static unsigned uid=0;
static task_t task=reinterpret_cast<task_t>(0x100);
static bool console_user=true;
static IOLock *IOLockAlloc(){return new IOLock;}
static void IOLockFree(IOLock *l){delete l;}
static void IOLockLock(IOLock *l){l->lock();}
static void IOLockUnlock(IOLock *l){l->unlock();}
static void IOFree(void *p,size_t){std::free(p);}
static void *current_task(){return task;}
static unsigned kauth_cred_get(){return uid;}
static unsigned kauth_cred_getuid(unsigned cred){return cred;}
static uint64_t mach_absolute_time(){return clock_ms*1000000;}
static void absolutetime_to_nanoseconds(uint64_t a,uint64_t *b){*b=a;}
static void clock_interval_to_deadline(unsigned n,uint64_t scale,uint64_t *out){*out=mach_absolute_time()+n*scale;}
static void qwzmac_call_enter_delayed(void *,uint64_t deadline){scheduled=deadline;}
struct IOExternalMethodDispatch {};
struct IOExternalMethodArguments {
 unsigned scalarInputCount=0,scalarOutputCount=0;
 void *structureInputDescriptor=nullptr,*structureOutputDescriptor=nullptr;
 size_t structureInputSize=0,structureOutputSize=0;
 const void *structureInput=nullptr;void *structureOutput=nullptr;
};
struct OSObject { virtual ~OSObject()=default; };
struct OSDictionary {};
struct IOService: OSObject {};
struct IOUserClient:IOService {
 bool initWithTask(task_t,void *,UInt32,OSDictionary *){return true;}
 bool start(IOService *){return true;}
 void free(){}
 bool inactive=false;
 bool isInactive(){return inactive;}
 void terminate(){inactive=true;}
 IOReturn clientHasPrivilege(task_t,unsigned p){return (p==kIOClientPrivilegeAdministrator ? uid==0 : console_user) ? 0:10;}
};
class Nfa765Wifi:public IOService {
public:
 IOLock *fAuthLock=IOLockAlloc(),*fIfLock=IOLockAlloc();
 nfa_auth_broker state{},*fAuth=&state;
 struct AuthPrepared { nfa_auth_identity identity;uint8_t password[128];uint16_t passwordLength;uint64_t deadline; } fAuthPrepared{};
 void authRadioPump();bool authPrepare(const qwzmac_native_join &);
 static uint64_t netAuthReady(void *,const uint8_t[6],const uint8_t[6],unsigned);
 static void netAuthRx(void *,uint64_t,unsigned,const uint8_t *,size_t);
 static void netAuthTxStatus(void *,uint64_t,uint32_t,int);
 uint8_t fMac[6]={2,0,0,0,0,1},activeMac[6]={2,0,0,0,0,1};void *fQwz=this;
 uint32_t fAuthRxLogs=0,fAuthLoggedPhase=0;uint64_t fAuthLoggedGeneration=0;
 void *fAuthTc=reinterpret_cast<void *>(1);
 bool fStopping=false;
 unsigned refs=1,clients=0;
 explicit Nfa765Wifi(bool enabled=true){nfa_auth_broker_init(fAuth,enabled);}
 ~Nfa765Wifi(){IOLockFree(fAuthLock);IOLockFree(fIfLock);}
 bool clientEnter(){IOLockLock(fIfLock);bool ok=!fStopping;if(ok)++clients;IOLockUnlock(fIfLock);return ok;}
 void clientExit(){IOLockLock(fIfLock);assert(clients);--clients;IOLockUnlock(fIfLock);}
 void retain(){++refs;}void release(){assert(refs>1);--refs;}
 IOReturn authRequest(uint64_t,uint32_t,IOExternalMethodArguments *);
 void authRelease(uint64_t);void authCancel(unsigned);
 static void authTc(thread_call_param_t,thread_call_param_t);
};
#define OSDynamicCast(type,value) dynamic_cast<type *>(value)

#define QWZ_SCAN_MAX 256
class Nfa765UserClient:public IOUserClient {
public:
 Nfa765Wifi *fDriver=nullptr;IOLock *fLock=nullptr;qwzmac_bss *fScan=nullptr;
 int fScanCount=0,fScanNext=0;bool fAuthClient=false,fAuthClosing=false;task_t fAuthTask=nullptr;
 bool initWithTask(task_t,void *,UInt32,OSDictionary *);
 bool start(IOService *);IOReturn clientClose();IOReturn clientDied();void free();
 IOReturn externalMethod(uint32_t,IOExternalMethodArguments *,IOExternalMethodDispatch *,OSObject *,void *);
};
#define QLOG(...) ((void)0)
static unsigned radio_tx,radio_apply,radio_abort;
static int radio_error;
static nfa_auth_mpdu submitted;
static uint64_t submitted_generation;
static uint32_t submitted_ticket;
extern "C" int qwzmac_qwz_active_mac(void *p,uint8_t own[6])
{
 auto d=static_cast<Nfa765Wifi *>(p);
 assert(d->fAuthLock->try_lock());d->fAuthLock->unlock();
 memcpy(own,d->activeMac,6);return 0;
}
extern "C" int qwzmac_qwz_auth_tx(void *p,uint64_t g,uint32_t t,unsigned f,const uint8_t *b,size_t n)
{
 auto d=static_cast<Nfa765Wifi *>(p);
 assert(d->fAuthLock->try_lock());d->fAuthLock->unlock();
 assert(f==d->fAuth->identity.frequency_mhz && n<=sizeof(submitted.bytes));
 submitted={};submitted.len=n;memcpy(submitted.bytes,b,n);
 ++radio_tx;submitted_generation=g;submitted_ticket=t;return radio_error;
}
extern "C" int qwzmac_qwz_auth_complete(void *p,uint64_t,const uint8_t *,const uint8_t *,unsigned,
 const uint8_t *pmk,const uint8_t *pmkid)
{
 auto d=static_cast<Nfa765Wifi *>(p);
 assert(d->fAuthLock->try_lock());d->fAuthLock->unlock();
 assert(d->fAuth->phase==NFA_AUTH_IDLE && pmk[0]==0x71 && pmkid[0]==0x82);
 ++radio_apply;return 0;
}
extern "C" void qwzmac_qwz_auth_abort(void *p,uint64_t)
{auto d=static_cast<Nfa765Wifi *>(p);assert(d->fAuthLock->try_lock());d->fAuthLock->unlock();++radio_abort;}
#include "../build/test/sae_radio_impl.cpp"
#include "../build/test/sae_userclient_impl.cpp"
static unsigned checks;
#define CHECK(x) do {++checks;assert(x);}while(0)
static bool zero(const void *p,size_t n){const auto *b=static_cast<const uint8_t *>(p);while(n--)if(*b++)return false;return true;}
static IOReturn call(Nfa765UserClient &c,uint32_t s,IOExternalMethodArguments &a)
{return c.externalMethod(s,&a,nullptr,nullptr,nullptr);}
static void open(Nfa765UserClient &c,Nfa765Wifi &d,UInt32 type=NFA_AUTH_CLIENT_TYPE)
{CHECK(c.initWithTask(task,nullptr,type,nullptr));CHECK(c.start(&d));}
static void begin(Nfa765Wifi &d)
{
 nfa_auth_identity id={};id.own[0]=id.peer[0]=2;id.own[5]=1;id.peer[5]=2;
 id.ssid[0]='x';id.ssid_len=1;id.frequency_mhz=6135;
 uint8_t pw[128]={1};uint64_t gen=0;
 CHECK(!nfa_auth_broker_begin(d.fAuth,&id,pw,32,clock_ms,&gen));CHECK(gen&&zero(pw,sizeof(pw)));
}
static void authorize_and_shapes()
{
 Nfa765Wifi d;Nfa765UserClient root,other,legacy,denied;
 uid=501;CHECK(!denied.initWithTask(task,nullptr,NFA_AUTH_CLIENT_TYPE,nullptr));denied.free();
 uid=0;CHECK(!denied.initWithTask(reinterpret_cast<task_t>(0x200),nullptr,NFA_AUTH_CLIENT_TYPE,nullptr));denied.free();
 CHECK(!denied.initWithTask(task,nullptr,123,nullptr));denied.free();
 open(root,d);open(other,d);open(legacy,d,0);CHECK(d.refs==4);
 IOExternalMethodArguments empty;
 CHECK(call(legacy,NFA_AUTH_CLAIM,empty)==kIOReturnNotPrivileged);
 CHECK(call(root,1,empty)==kIOReturnUnsupported);
 CHECK(call(root,NFA_AUTH_CLAIM,empty)==0);
 CHECK(call(other,NFA_AUTH_CLAIM,empty)==kIOReturnBusy);
 begin(d);
 nfa_auth_event event;memset(&event,0xa5,sizeof(event));
 IOExternalMethodArguments get;get.structureOutput=&event;get.structureOutputSize=sizeof(event);
 CHECK(call(other,NFA_AUTH_NEXT,get)==kIOReturnNotOpen&&zero(&event,sizeof(event)));
 CHECK(d.fAuth->phase==NFA_AUTH_PENDING);
 nfa_auth_completion c={};c.version=NFA_AUTH_VERSION;c.size=sizeof(c);memset(c.pmk,0xa5,32);
 IOExternalMethodArguments complete;complete.structureInput=&c;complete.structureInputSize=sizeof(c);
 task=reinterpret_cast<task_t>(0x200);
 CHECK(call(root,NFA_AUTH_COMPLETE,complete)==kIOReturnNotPrivileged&&zero(&c,sizeof(c)));
 task=reinterpret_cast<task_t>(0x100);uid=501;
 CHECK(call(root,NFA_AUTH_CLAIM,empty)==kIOReturnNotPrivileged);
 uid=0;
 get.scalarInputCount=1;CHECK(call(root,NFA_AUTH_NEXT,get)==kIOReturnBadArgument);get.scalarInputCount=0;
 get.structureOutputDescriptor=&get;CHECK(call(root,NFA_AUTH_NEXT,get)==kIOReturnBadArgument);get.structureOutputDescriptor=nullptr;
 --get.structureOutputSize;CHECK(call(root,NFA_AUTH_NEXT,get)==kIOReturnBadArgument);++get.structureOutputSize;
 CHECK(call(root,NFA_AUTH_NEXT,get)==0&&event.kind==NFA_AUTH_START&&event.password_len==32);
 nfa_auth_wipe(&event,sizeof(event));CHECK(zero(d.fAuth->queue,sizeof(d.fAuth->queue)));
 c={};c.version=99;c.size=sizeof(c);memset(c.pmk,0xa5,32);
 CHECK(call(root,NFA_AUTH_COMPLETE,complete)==kIOReturnBadArgument&&zero(&c,sizeof(c)));
 CHECK(root.clientClose()==0&&!d.fAuth->owner&&zero(d.fAuth->queue,sizeof(d.fAuth->queue)));
 CHECK(call(root,NFA_AUTH_CLAIM,empty)==kIOReturnOffline);
 CHECK(call(other,NFA_AUTH_CLAIM,empty)==0);begin(d);
 CHECK(other.clientDied()==0&&!d.fAuth->owner&&zero(d.fAuth->queue,sizeof(d.fAuth->queue)));
 root.free();other.free();legacy.clientClose();legacy.free();CHECK(d.refs==1&&!d.clients);
}
static void disabled_offline_timer()
{
 Nfa765Wifi d(false);Nfa765UserClient c;open(c,d);
 IOExternalMethodArguments a;CHECK(call(c,NFA_AUTH_CLAIM,a)==kIOReturnUnsupported);
 nfa_auth_status s={};a.structureOutput=&s;a.structureOutputSize=sizeof(s);
 CHECK(call(c,NFA_AUTH_STATUS,a)==0&&s.features==0);
 c.clientClose();c.free();
 Nfa765Wifi e;Nfa765UserClient ec;open(ec,e);a={};CHECK(call(ec,NFA_AUTH_CLAIM,a)==0);begin(e);
 clock_ms+=5000;scheduled=0;Nfa765Wifi::authTc(&e,nullptr);
 CHECK(e.fAuth->phase==NFA_AUTH_IDLE&&e.fAuth->reason==NFA_AUTH_REASON_TIMEOUT&&scheduled>0);
 CHECK(e.fAuth->count==1&&e.fAuth->queue[e.fAuth->head].kind==NFA_AUTH_CANCEL);
 e.fStopping=true;scheduled=0;Nfa765Wifi::authTc(&e,nullptr);CHECK(!scheduled&&!e.clients);
 CHECK(call(ec,NFA_AUTH_CLAIM,a)==kIOReturnOffline);
 nfa_auth_completion completion={};memset(completion.pmk,0xa5,32);
 a.structureInput=&completion;a.structureInputSize=sizeof(completion);
 CHECK(call(ec,NFA_AUTH_COMPLETE,a)==kIOReturnOffline&&zero(&completion,sizeof(completion)));
 ec.clientDied();ec.free();CHECK(e.refs==1&&zero(e.fAuth->queue,sizeof(e.fAuth->queue)));
}
static void radio_orchestration()
{
 Nfa765Wifi d;qwzmac_native_join r={};
 r.secured=2;r.ssid_len=1;r.ssid[0]='x';r.bssid[0]=2;r.bssid[5]=2;
 r.frequency_mhz=6135;r.password_len=6;memcpy(r.password,"secret",6);
 CHECK(!d.authPrepare(r));CHECK(!nfa_auth_broker_claim(d.fAuth,1));
 CHECK(d.authPrepare(r));CHECK(!zero(&d.fAuthPrepared,sizeof(d.fAuthPrepared)));
 CHECK(!Nfa765Wifi::netAuthReady(&d,d.fMac,r.bssid,5955));
 CHECK(zero(&d.fAuthPrepared,sizeof(d.fAuthPrepared)));
 CHECK(d.authPrepare(r));uint64_t g=Nfa765Wifi::netAuthReady(&d,d.fMac,r.bssid,6135);
 CHECK(g==1 && zero(&d.fAuthPrepared,sizeof(d.fAuthPrepared)));
 nfa_auth_event e={};CHECK(!nfa_auth_broker_next(d.fAuth,1,clock_ms,&e));
 nfa_auth_wipe(&e,sizeof(e));
 auto commit=[&](uint64_t gen) {
  nfa_auth_tx tx={};tx.version=1;tx.size=sizeof(tx);tx.generation=gen;
  tx.frequency_mhz=6135;tx.body_len=104;tx.body[0]=3;tx.body[2]=1;tx.body[4]=126;tx.body[6]=19;
  return tx;
 };
 nfa_auth_tx tx=commit(g);CHECK(!nfa_auth_broker_tx(d.fAuth,1,&tx,clock_ms));
 unsigned before=radio_tx;d.authRadioPump();
 CHECK(radio_tx==before+1 && d.fAuth->tx_inflight && !d.fAuth->commit_sent);
 CHECK(submitted.len==128 && !memcmp(submitted.bytes+4,r.bssid,6) &&
       !memcmp(submitted.bytes+10,d.fMac,6) && !memcmp(submitted.bytes+16,r.bssid,6));
 CHECK(submitted_generation==g && submitted_ticket==1);
 Nfa765Wifi::netAuthTxStatus(&d,g,2,1);CHECK(!d.fAuth->commit_sent);
 Nfa765Wifi::netAuthTxStatus(&d,g,1,1);CHECK(d.fAuth->commit_sent);
 // Feed real MPDU boundary with an AP Commit; no test copy of RX dispatch.
 nfa_auth_identity id=d.fAuth->identity;
 auto peer_rx=[&](nfa_auth_tx body) {
  nfa_auth_mpdu mpdu={};CHECK(!nfa_auth_mgmt_build(&id,&body,0,&mpdu));
  memcpy(mpdu.bytes+4,id.own,6);memcpy(mpdu.bytes+10,id.peer,6);
  Nfa765Wifi::netAuthRx(&d,g,6135,mpdu.bytes,mpdu.len);
 };
 peer_rx(commit(g));CHECK(d.fAuth->peer_commit);
 nfa_auth_tx confirm=commit(g);confirm.body_len=40;confirm.body[2]=2;confirm.body[4]=0;
 CHECK(!nfa_auth_broker_tx(d.fAuth,1,&confirm,clock_ms));d.authRadioPump();
 CHECK(d.fAuth->tx_inflight && !d.fAuth->confirm_sent);
 peer_rx(confirm);CHECK(d.fAuth->peer_confirm);
 nfa_auth_completion done={};done.version=1;done.size=sizeof(done);done.generation=g;done.success=1;
 memset(done.pmk,0x71,32);memset(done.pmkid,0x82,16);
 CHECK(!nfa_auth_broker_complete(d.fAuth,1,&done,clock_ms));
 before=radio_apply;d.authRadioPump();CHECK(radio_apply==before);
 Nfa765Wifi::netAuthTxStatus(&d,g,submitted_ticket,1);d.authRadioPump();
 CHECK(radio_apply==before+1 && zero(&d.fAuth->result,sizeof(d.fAuth->result)));
 CHECK(d.authPrepare(r));uint64_t next=Nfa765Wifi::netAuthReady(&d,d.fMac,r.bssid,6135);
 CHECK(next==g+1);CHECK(!nfa_auth_broker_next(d.fAuth,1,clock_ms,&e));nfa_auth_wipe(&e,sizeof(e));
 tx=commit(next);CHECK(!nfa_auth_broker_tx(d.fAuth,1,&tx,clock_ms));
 radio_error=ENOBUFS;d.authRadioPump();radio_error=0;
 CHECK(d.fAuth->phase==NFA_AUTH_IDLE && d.fAuth->reason==NFA_AUTH_REASON_TX_FAILED);
 Nfa765Wifi::netAuthTxStatus(&d,g,2,1);CHECK(d.fAuth->phase==NFA_AUTH_IDLE);
 d.authRadioPump();CHECK(radio_abort);
 CHECK(d.authPrepare(r));d.authRelease(2);CHECK(d.fAuthPrepared.passwordLength);
 d.authRelease(1);CHECK(zero(&d.fAuthPrepared,sizeof(d.fAuthPrepared)));
 CHECK(!nfa_auth_broker_claim(d.fAuth,1));CHECK(d.authPrepare(r));clock_ms+=10000;
 d.authRadioPump();CHECK(zero(&d.fAuthPrepared,sizeof(d.fAuthPrepared)));
 d.activeMac[5]^=0x80;
 CHECK(d.authPrepare(r));
 CHECK(!memcmp(d.fAuthPrepared.identity.own,d.activeMac,6));
 CHECK(memcmp(d.fAuthPrepared.identity.own,d.fMac,6));
 CHECK(!Nfa765Wifi::netAuthReady(&d,d.fMac,r.bssid,6135));
 CHECK(d.authPrepare(r));
 CHECK(Nfa765Wifi::netAuthReady(&d,d.activeMac,r.bssid,6135));
 d.authCancel(NFA_AUTH_REASON_MAC);
}
static void concurrent_close()
{
 for(unsigned iteration=0;iteration<100;++iteration){
  Nfa765Wifi d;Nfa765UserClient c;open(c,d);IOExternalMethodArguments a;
  CHECK(call(c,NFA_AUTH_CLAIM,a)==0);begin(d);
  std::atomic<bool> start{false};std::atomic<unsigned> outcome{99};
  std::thread poll([&]{while(!start.load())std::this_thread::yield();nfa_auth_event e={};IOExternalMethodArguments get;
   get.structureOutput=&e;get.structureOutputSize=sizeof(e);outcome=unsigned(call(c,NFA_AUTH_NEXT,get));nfa_auth_wipe(&e,sizeof(e));});
  start=true;CHECK(c.clientClose()==0);poll.join();
  CHECK(outcome==0||outcome==unsigned(kIOReturnOffline));
  CHECK(!d.fAuth->owner&&zero(d.fAuth->queue,sizeof(d.fAuth->queue)));
  c.free();CHECK(d.refs==1&&!d.clients);
 }
}
int main()
{
 radio_orchestration();
 authorize_and_shapes();disabled_offline_timer();concurrent_close();
 std::printf("SAE user-client boundary: %u checks, 0 failures (host IOKit shims)\n",checks);
}
