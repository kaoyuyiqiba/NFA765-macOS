// Research only. Calls the framework's normal permission-checked interface.
// Default mode reads status; no pairing, settings, or service changes.
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdint>
#include <cstdlib>

using MBHandle = void *;
using SessionCallback = void (*)(MBHandle, uint32_t, int, void *);
struct SessionCallbacks { SessionCallback event; };
static void *framework;
static int (*detach)(MBHandle *);
static int (*fromAddress)(MBHandle,const uint8_t *,MBHandle *);
static int (*connected)(MBHandle,uint32_t *);
static int (*supported)(MBHandle,uint32_t *);
static uint8_t address[6];
static bool completed=false;

static void sessionEvent(MBHandle session,uint32_t event,int result,void *) {
    printf("MobileBluetooth session event=%u result=%d\n",event,result);
    if(completed || event!=0)return;
    completed=true;
    if(result || !session)exit(1);
    MBHandle device=nullptr;
    int status=fromAddress(session,address,&device);
    printf("Paired device lookup result=%d available=%d\n",status,device!=nullptr);
    if(!status && device) {
        uint32_t active=0,available=0;
        int a=connected(device,&active),b=supported(device,&available);
        printf("Connected services status=%d mask=0x%08x\n",a,active);
        printf("Supported services status=%d mask=0x%08x\n",b,available);
        if(a || b)status=1;
    } else status=1;
    printf("Session detach result=%d\n",detach(&session));
    exit(status?1:0);
}

int main(int argc,char **argv) {
    if(argc!=2)return 2;
    unsigned parts[6];char tail;
    if(sscanf(argv[1],"%2x:%2x:%2x:%2x:%2x:%2x%c",parts,parts+1,parts+2,parts+3,parts+4,parts+5,&tail)!=6)return 2;
    for(unsigned i=0;i<6;i++)address[i]=uint8_t(parts[i]);
    setvbuf(stdout,nullptr,_IOLBF,0);
    framework=dlopen("/System/Library/PrivateFrameworks/MobileBluetooth.framework/MobileBluetooth",RTLD_NOW|RTLD_LOCAL);
    if(!framework){fputs(dlerror(),stderr);return 1;}
    auto attach=reinterpret_cast<int (*)(const char *,const SessionCallbacks *,void *,dispatch_queue_t)>(dlsym(framework,"BTSessionAttachWithQueue"));
    detach=reinterpret_cast<decltype(detach)>(dlsym(framework,"BTSessionDetachWithQueue"));
    fromAddress=reinterpret_cast<decltype(fromAddress)>(dlsym(framework,"BTDeviceFromAddress"));
    connected=reinterpret_cast<decltype(connected)>(dlsym(framework,"BTDeviceGetConnectedServices"));
    supported=reinterpret_cast<decltype(supported)>(dlsym(framework,"BTDeviceGetSupportedServices"));
    if(!attach || !detach || !fromAddress || !connected || !supported)return 1;
    static SessionCallbacks callbacks{sessionEvent};
    printf("Session attach request result=%d\n",attach("org.nfa765.aptx.service-probe",&callbacks,nullptr,dispatch_get_main_queue()));
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        fputs("MobileBluetooth permission/session timeout; no service changes requested\n",stderr);_Exit(124);
    });
    dispatch_main();
}
