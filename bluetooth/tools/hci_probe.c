// USB HCI diagnostics for this machine's exact 0489:E0E1 controller.
// Open succeeds only when bluetoothd releases the interface. No firmware or pairing writes.
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

static IOUSBDeviceInterface **device;
static IOUSBInterfaceInterface **interface;
static CFRunLoopSourceRef source;
static UInt8 eventPipe;
static volatile int done;
static IOReturn readResult;
static size_t received;
static void completed(void *ref, IOReturn result, void *length) {
    (void)ref; readResult=result; received=(size_t)length; done=1;
}
static int event(uint8_t *bytes, size_t capacity) {
    done=0; received=0;
    IOReturn r=(*interface)->ReadPipeAsync(interface,eventPipe,bytes,(UInt32)capacity,completed,NULL);
    if(r) {printf("ReadPipeAsync error=%08x\n",r);return -1;}
    CFAbsoluteTime deadline=CFAbsoluteTimeGetCurrent()+2;
    while(!done && CFAbsoluteTimeGetCurrent()<deadline)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode,0.02,true);
    if(!done) {
        (*interface)->AbortPipe(interface,eventPipe);
        for(int i=0;i<25 && !done;i++) CFRunLoopRunInMode(kCFRunLoopDefaultMode,0.02,true);
        printf("event timeout\n");return -1;
    }
    if(readResult) {printf("event read error=%08x\n",readResult);return -1;}
    printf("RX");for(size_t i=0;i<received;i++)printf(" %02x",bytes[i]);puts("");
    return (int)received;
}
static int command(uint16_t opcode,const uint8_t *parameters,uint8_t count) {
    uint8_t bytes[258]={(uint8_t)opcode,(uint8_t)(opcode>>8),count};
    if(count)memcpy(bytes+3,parameters,count);
    IOUSBDevRequest request={0};request.bmRequestType=0x20;request.wLength=(UInt16)(count+3);request.pData=bytes;
    printf("TX");for(unsigned i=0;i<count+3u;i++)printf(" %02x",bytes[i]);puts("");
    IOReturn r=(*device)->DeviceRequest(device,&request);
    if(r) {printf("DeviceRequest error=%08x\n",r);return -1;}
    for(int i=0;i<20;i++) {
        uint8_t response[1024];int n=event(response,sizeof(response));if(n<0)return -1;
        if(n>=6 && response[0]==0x0e && response[3]==(uint8_t)opcode && response[4]==(uint8_t)(opcode>>8)) {
            if(opcode==0x1001 && n>=14 && response[5]==0)
                printf("HCI=%u revision=%04x LMP=%u manufacturer=%04x subversion=%04x\n",response[6],response[7]|response[8]<<8,response[9],response[10]|response[11]<<8,response[12]|response[13]<<8);
            if(opcode==0x1009 && n>=12 && response[5]==0)
                printf("BD_ADDR=%02X:%02X:%02X:%02X:%02X:%02X\n",response[11],response[10],response[9],response[8],response[7],response[6]);
            return response[5];
        }
    }
    return -1;
}
static void closeAll(void) {
    if(source){CFRunLoopRemoveSource(CFRunLoopGetCurrent(),source,kCFRunLoopDefaultMode);CFRelease(source);}
    if(interface){(*interface)->USBInterfaceClose(interface);(*interface)->Release(interface);}
    if(device){(*device)->USBDeviceClose(device);(*device)->Release(device);}
}
int main(int argc,char **argv) {
    setbuf(stdout,NULL);
    io_iterator_t iterator=0;
    CFMutableDictionaryRef matching=IOServiceMatching(kIOUSBDeviceClassName);
    int vendor=0x0489,product=0xe0e1;
    CFNumberRef vn=CFNumberCreate(NULL,kCFNumberIntType,&vendor),pn=CFNumberCreate(NULL,kCFNumberIntType,&product);
    CFDictionarySetValue(matching,CFSTR(kUSBVendorID),vn);CFDictionarySetValue(matching,CFSTR(kUSBProductID),pn);
    CFRelease(vn);CFRelease(pn);
    if(IOServiceGetMatchingServices(kIOMainPortDefault,matching,&iterator))return 2;
    io_service_t service=IOIteratorNext(iterator);IOObjectRelease(iterator);
    if(!service){puts("exact USB device absent");return 2;}
    IOCFPlugInInterface **plugin=NULL;SInt32 score;
    IOReturn r=IOCreatePlugInInterfaceForService(service,kIOUSBDeviceUserClientTypeID,kIOCFPlugInInterfaceID,&plugin,&score);
    IOObjectRelease(service);if(r||!plugin){printf("plugin error=%08x\n",r);return 2;}
    HRESULT q=(*plugin)->QueryInterface(plugin,CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID),(LPVOID*)&device);
    (*plugin)->Release(plugin);if(q||!device)return 2;
    r=(*device)->USBDeviceOpen(device);if(r){printf("device open error=%08x\n",r);(*device)->Release(device);return 2;}
    IOUSBFindInterfaceRequest find={0xe0,1,1,0};
    r=(*device)->CreateInterfaceIterator(device,&find,&iterator);if(r){closeAll();return 2;}
    while((service=IOIteratorNext(iterator))) {
        plugin=NULL;r=IOCreatePlugInInterfaceForService(service,kIOUSBInterfaceUserClientTypeID,kIOCFPlugInInterfaceID,&plugin,&score);IOObjectRelease(service);
        if(r||!plugin)continue;
        IOUSBInterfaceInterface **candidate=NULL;
        q=(*plugin)->QueryInterface(plugin,CFUUIDGetUUIDBytes(kIOUSBInterfaceInterfaceID),(LPVOID*)&candidate);(*plugin)->Release(plugin);
        if(q||!candidate)continue;
        UInt8 number=255;(*candidate)->GetInterfaceNumber(candidate,&number);
        if(number!=0){(*candidate)->Release(candidate);continue;}
        interface=candidate;break;
    }
    IOObjectRelease(iterator);if(!interface){puts("HCI interface absent");closeAll();return 2;}
    r=(*interface)->USBInterfaceOpen(interface);if(r){printf("interface open error=%08x\n",r);closeAll();return 2;}
    UInt8 endpoints=0;(*interface)->GetNumEndpoints(interface,&endpoints);
    for(UInt8 pipe=1;pipe<=endpoints;pipe++) {
        UInt8 direction,number,type,interval;UInt16 packet;
        r=(*interface)->GetPipeProperties(interface,pipe,&direction,&number,&type,&packet,&interval);
        if(!r){printf("pipe=%u direction=%u endpoint=%u type=%u packet=%u interval=%u\n",pipe,direction,number,type,packet,interval);if(direction==kUSBIn&&type==kUSBInterrupt)eventPipe=pipe;}
    }
    if(!eventPipe){closeAll();return 2;}
    r=(*interface)->CreateInterfaceAsyncEventSource(interface,&source);if(r){closeAll();return 2;}
    CFRunLoopAddSource(CFRunLoopGetCurrent(),source,kCFRunLoopDefaultMode);
    if(argc>1 && strcmp(argv[1],"reset")==0) command(0x0c03,NULL,0);
    int failures=0;
    if(argc>1 && strcmp(argv[1],"commands")==0) {
        // Explicit diagnostic sequences, e.g. 200c:0000. No implicit writes.
        for(int i=2;i<argc;i++) {
            const char *arg=argv[i]; char *end=NULL;
            unsigned long op=strtoul(arg,&end,16);
            if(op>0xffff || end!=arg+4 || (*end && *end!=':')) {failures++;break;}
            uint8_t parameters[255];size_t length=0;
            if(*end==':') {
                end++;
                while(*end) {
                    if(length>=sizeof(parameters)||!end[1] ||
                       !isxdigit((unsigned char)end[0]) ||
                       !isxdigit((unsigned char)end[1])) {failures++;break;}
                    char pair[3]={end[0],end[1],0};char *tail;
                    unsigned long byte=strtoul(pair,&tail,16);
                    if(*tail){failures++;break;}
                    parameters[length++]=(uint8_t)byte;end+=2;
                }
            }
            if(*end)break;
            int status=command((uint16_t)op,parameters,(uint8_t)length);
            printf("opcode=%04lx status=%d\n",op,status);
            if(status)failures++;
        }
        closeAll();return failures?1:0;
    }
    const uint16_t queries[]={0x1001,0x1009,0x1002,0x1003,0x2003,0x2007,0x200f};
    for(unsigned i=0;i<sizeof(queries)/sizeof(queries[0]);i++)if(command(queries[i],NULL,0))failures++;
    closeAll();return failures?1:0;
}
