/* Targeted TCP diagnostics, immutable test filter and bounded storage.
 * No logging, allocations or property changes in per-packet observers.
 * GPL-2.0-only. */
#include "QwzAirport.hpp"
#include <kern/clock.h>
#include <sys/kpi_mbuf.h>

void QwzAirport::initTcpDebug()
{
 if (fTcp || !fDebugEnabled || getProperty("NfaTcpDebug")!=kOSBooleanTrue) return;
 uint64_t peer=0xc0a832f0,port=5201;
 if (auto n=OSDynamicCast(OSNumber,getProperty("NfaTcpDebugPeer"))) peer=n->unsigned64BitValue();
 if (auto n=OSDynamicCast(OSNumber,getProperty("NfaTcpDebugPort"))) port=n->unsigned64BitValue();
 if (!peer || peer>0xffffffffULL || !port || port>65535) return;
 fTcpLock=IOSimpleLockAlloc();
 if (!fTcpLock) return;
 fTcp=static_cast<NfaTcp::Snapshot *>(IOMalloc(sizeof(*fTcp)));
 if (!fTcp) { IOSimpleLockFree(fTcpLock);fTcpLock=nullptr;return; }
 bzero(fTcp,sizeof(*fTcp));fTcp->version=NfaTcp::Version;fTcp->size=sizeof(*fTcp);
 fTcp->peer_ip=uint32_t(peer);fTcp->peer_port=uint32_t(port);
 setProperty("NfaTcpDebugActive",true);
 setProperty("NfaTcpDebugBytes",uint64_t(sizeof(*fTcp)),32);
}
uint64_t QwzAirport::tcpNow() const
{
 if (!fTcp) return 0;
 uint64_t abs,ns;clock_get_uptime(&abs);absolutetime_to_nanoseconds(abs,&ns);return ns;
}
bool QwzAirport::tcpObserve(unsigned stage,const void *bytes,size_t length)
{
 if (!fTcp || stage>=NfaTcp::Stages) return false;
 NfaTcp::Packet p={};
 int result=NfaTcp::parse(bytes,length,fTcp->peer_ip,fTcp->peer_port,p);
 uint64_t now=result==1 ? tcpNow():0;
 IOSimpleLockLock(fTcpLock);
 ++fTcp->observed[stage];
 if (result==-1)++fTcp->malformed[stage];
 else if(result==-2)++fTcp->fragmented[stage];
 else if(result==1 && p.direction==(stage!=NfaTcp::TxAccepted)) NfaTcp::observe(*fTcp,stage,p,now);
 else ++fTcp->filtered[stage];
 IOSimpleLockUnlock(fTcpLock);
 return result==1;
}
void QwzAirport::tcpCompare(mbuf_t packet,const void *original,size_t length)
{
 if (!fTcp || !packet || !original || length>2318) return;
 // Fixed 256-byte stack buffer, exact comparison; never retain packet/payload.
 uint8_t chunk[256];bool mismatch=false,readError=false;
 for (size_t off=0;off<length;off+=sizeof(chunk)) {
  size_t n=length-off;if(n>sizeof(chunk))n=sizeof(chunk);
  if (mbuf_copydata(packet,off,n,chunk)) { readError=true;break; }
  if (memcmp(chunk,static_cast<const uint8_t *>(original)+off,n)) { mismatch=true;break; }
 }
 IOSimpleLockLock(fTcpLock);
 ++fTcp->copy_checks;fTcp->copy_mismatches+=mismatch;fTcp->copy_read_errors+=readError;
 IOSimpleLockUnlock(fTcpLock);
}
void QwzAirport::tcpDuration(bool tx,uint64_t before)
{
 if (!before || !fTcp) return;
 uint64_t now=tcpNow();if(now<before)return;
 IOSimpleLockLock(fTcpLock);
 if (tx)NfaTcp::duration(fTcp->tx_call_hist,fTcp->tx_call_max_ns,now-before);
 else NfaTcp::duration(fTcp->rx_call_hist,fTcp->rx_call_max_ns,now-before);
 IOSimpleLockUnlock(fTcpLock);
}
void QwzAirport::tcpTxMetadata(mbuf_t packet)
{
 if (!fTcp || !packet) return;
 mbuf_csum_request_flags_t csum=0;mbuf_tso_request_flags_t tso=0;uint32_t value=0,mss=0;
 int a=mbuf_get_csum_requested(packet,&csum,&value),b=mbuf_get_tso_requested(packet,&tso,&mss);
 IOSimpleLockLock(fTcpLock);
 fTcp->tx_metadata_errors+=(a!=0 || b!=0);
 if (!a) { fTcp->tx_csum_requests+=csum!=0;fTcp->tx_csum_flags_or|=csum; }
 if (!b) { fTcp->tx_tso_requests+=tso!=0;fTcp->tx_tso_flags_or|=tso;fTcp->tx_last_mss=mss; }
 IOSimpleLockUnlock(fTcpLock);
}
void QwzAirport::publishTcpDebug(uint64_t now)
{
 if (!fTcp) return;
 auto snapshot=static_cast<NfaTcp::Snapshot *>(IOMalloc(sizeof(NfaTcp::Snapshot)));
 if (!snapshot)return;
 IOSimpleLockLock(fTcpLock);memcpy(snapshot,fTcp,sizeof(*snapshot));IOSimpleLockUnlock(fTcpLock);
 snapshot->sample_ns=now;
 auto data=OSData::withBytes(snapshot,sizeof(*snapshot));IOFree(snapshot,sizeof(*snapshot));
 if (data) { setProperty("NfaTcpDebugSnapshot",data);data->release(); }
}
