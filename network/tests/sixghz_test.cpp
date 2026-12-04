#include "../airport/Scan.hpp"
#include "../airport/Join.hpp"
#include <cassert>
#include <cstdio>
#include <random>
int main() {
 char country[3];
 assert(qwzmac_6_country_config("US",2,country) && !memcmp(country,"US",3));
 assert(qwzmac_6_country_config("00",2,country) && !memcmp(country,"00",3));
 assert(qwzmac_6_country_config(nullptr,0,country) && !country[0]);
 for (const char *bad:{"us","U1","USA"," U","U","\"U","../"}) {
  assert(!qwzmac_6_country_config(bad,strlen(bad),country));assert(!country[0]);
 }
 assert(!qwzmac_6_country_config(nullptr,2,country));
 auto *s=new qwzmac_6_state{};
 assert(qwzmac_6_number(5955)==1 && qwzmac_6_number(7115)==233 && qwzmac_6_number(5935)==2);
 for(unsigned f:{0U,2412U,5180U,5925U,5945U,5956U,7135U}) assert(!qwzmac_6_number(f));
 assert(qwzmac_6_psc(5975) && qwzmac_6_psc(7095) && !qwzmac_6_psc(5955));
 qwzmac_6_add_rule(s,5925,7125,160,0,23,0);assert(s->count==60);
 auto count=s->count;qwzmac_6_add_rule(s,5925,7125,160,0,20,0);assert(s->count==count && s->channels[0].maxpower==20);
 uint8_t frame[2048]={0x80};frame[16]=2;frame[21]=9;frame[32]=100;frame[34]=0x11;
 const uint8_t ies[]={0,8,'E','l','r','i','c','_','6','G',48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,8,0xc0,0,244,1,0x20,255,2,59,0};
 memcpy(frame+36,ies,sizeof(ies));size_t len=36+sizeof(ies);
 qwzmac_scan_request req={};req.restricted=1;req.channels6[1/8]|=1U<<(1%8);
 assert(!qwzmac_6_observe(s,0,5955,frame,len,-50,&req));
 assert(!qwzmac_6_observe(s,1,5975,frame,len,-50,&req));
 assert(qwzmac_6_observe(s,1,5955,frame,len,-50,&req));assert(s->bss_count==1 && s->ticket==1);
 assert(s->bss[0].channel==1 && s->bss[0].freq_mhz==5955 && s->bss[0].ssid_len==8);
 QwzScan::Message m;assert(QwzScan::encode(s->bss[0],m));
 assert(m.metadata.channelSpec==0x5001 && m.metadata.channel==1 && m.metadata.ieLength==sizeof(ies));
 assert(!memcmp(m.ies,ies,sizeof(ies))); // SAE/PMF/RSNXE must not be downgraded.
 assert(qwzmac_6_observe(s,1,5955,frame,len,-45,&req));assert(s->bss_count==1 && s->bss[0].rssi_dbm==-45);
 assert(qwzmac_6_observe(s,2,5955,frame,len,-44,&req));assert(s->ticket==2 && s->bss_count==1);
 for(size_t n=0;n<len;++n) {if(n==46 || n==68 || n==71)continue; // valid complete IE prefixes
  auto before=s->bss[0];int ok=qwzmac_6_observe(s,2,5955,frame,n,-10,&req);
  if(!ok)assert(!memcmp(&before,&s->bss[0],sizeof(before)));
 }
 uint8_t bad[sizeof(frame)];memcpy(bad,frame,sizeof(frame));bad[37]=33;assert(!qwzmac_6_observe(s,2,5955,bad,len,-1,&req));
 memcpy(bad,frame,sizeof(frame));bad[len-1]=250;assert(!qwzmac_6_observe(s,2,5955,bad,len-1,-1,&req));
 memcpy(bad,frame,sizeof(frame));bad[16]=1;assert(!qwzmac_6_observe(s,2,5955,bad,len,-1,&req));
 req.ssid_len=1;req.ssid[0]='x';assert(!qwzmac_6_observe(s,3,5955,frame,len,-1,&req));req.ssid_len=0;
 for(unsigned i=0;i<64;++i){frame[21]=uint8_t(i);assert(qwzmac_6_observe(s,4,5955,frame,len,-50,&req));}
 frame[21]=255;assert(!qwzmac_6_observe(s,4,5955,frame,len,-50,&req));assert(s->bss_count==64);
 auto b=s->bss[0];b.freq_mhz=5975;assert(!QwzScan::encode(b,m));b.freq_mhz=65535;assert(!QwzScan::encode(b,m));
 uint8_t wire[0x58+24]={};wire[0x40]=1;wire[0x54]=2;
 wire[0x58+4]=1;wire[0x58+8]=8; // 2.4GHz channel1
 wire[0x64+4]=1;wire[0x64+9]=0x20; // 6GHz channel1, distinct bitmap
 AirportWCL::ScanRequest scan;assert(AirportWCL::decodeScan(wire,sizeof(wire),scan));
 assert(scan.channels[0]==2 && scan.channels6[0]==2);
 auto request=QwzScan::driverRequest(scan);assert(request.channels[0]==2 && request.channels6[0]==2);
 AirportWCL::NativeChannelInfo info={};assert(AirportWCL::appendChannel(info,1,false,false,true,false,false,true));assert(info.channelSpec[0]==0x5001);
 std::mt19937 rng(765);
 for(unsigned i=0;i<30000;++i){size_t n=rng()%sizeof(frame);for(size_t j=0;j<n;++j)bad[j]=uint8_t(rng());qwzmac_6_observe(s,9,5955,bad,n,-50,&req);}
 qwzmac_native_join joined={};AirportWCL::JoinRequest join={};
 join.lowerAuth=1;join.upperAuth=1U<<3;join.ssidLength=1;join.ssid[0]='x';
 join.keyLength=32;join.keyCipher=6;join.bssid[0]=2;join.channelSpec=0x5025;
 assert(!QwzJoin::translate(join,joined)); // 6GHz cannot silently reuse WPA2 legacy path
 delete s;puts("6GHz frequency/PSC/SAE-preservation/frame-boundary/cache/ticket/wire/fuzz tests: OK");
}
