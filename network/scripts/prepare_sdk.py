#!/usr/bin/env python3
"""Local SDK overlay: name four occupied IONetworkController ABI slots.

No implementation or successful stub is supplied: each vtable entry refers
straight to the real exported IONetworkingFamily method at the same slot.
The ABI checker verifies the mapping against the target kernel collection.
"""
from pathlib import Path
import hashlib, json, subprocess
root=Path(__file__).resolve().parent.parent
sdk=Path(subprocess.check_output(['xcrun','--sdk','macosx','--show-sdk-path'],text=True).strip())
source=sdk/'System/Library/Frameworks/Kernel.framework/Headers/IOKit/network/IONetworkController.h'
s=source.read_text()
methods={2:'11outputStartEP18IONetworkInterfacej',3:'27setInputPacketPollingEnableEP18IONetworkInterfaceb',4:'16pollInputPacketsEP18IONetworkInterfacejP11IOMbufQueuePv',5:'28networkInterfaceNotificationEP18IONetworkInterfacejPv'}
for slot,method in methods.items():
 old=f'OSMetaClassDeclareReservedUnused( IONetworkController,  {slot});'
 assert s.count(old)==1, 'Unexpected SDK header; re-audit ABI before building'
 s=s.replace(old,f'virtual void _RESERVEDIONetworkController{slot}() __asm__("__ZN19IONetworkController{method}");')
output=root/'build/sdk-overlay/IOKit/network/IONetworkController.h'
output.parent.mkdir(parents=True,exist_ok=True)
output.write_text(s)
(root/'build/sdk-overlay/provenance.json').write_text(json.dumps({'source':str(source),'source_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),'overlay_sha256':hashlib.sha256(output.read_bytes()).hexdigest(),'reserved_slot_aliases':methods},indent=2)+'\n')

# IOEthernetInterface is subclassed by the native front's BSD endpoint.
# Six SDK reserved slots are occupied by real exports on 24H32 as well.
source=sdk/'System/Library/Frameworks/Kernel.framework/Headers/IOKit/network/IONetworkInterface.h'
s=source.read_text()
methods={5:'24configureOutputPullModelEjjjjj',6:'27configureInputPacketPollingEjj',
 7:'23reportDataTransferRatesEyyyy',8:'20dequeueOutputPacketsEjPP6__mbufS2_PjPy',
 9:'36dequeueOutputPacketsWithServiceClassEj18IOMbufServiceClassPP6__mbufS3_PjPy',
 10:'18enqueueInputPacketEP6__mbufP11IOMbufQueuej'}
for slot,method in methods.items():
 old=f'OSMetaClassDeclareReservedUnused( IONetworkInterface, {slot:2d});'
 assert s.count(old)==1, 'Unexpected interface SDK header; re-audit ABI'
 s=s.replace(old,f'virtual void _RESERVEDIONetworkInterface{slot}() __asm__("__ZN18IONetworkInterface{method}");')
output=root/'build/sdk-overlay/IOKit/network/IONetworkInterface.h'
output.write_text(s)
(root/'build/sdk-overlay/interface-provenance.json').write_text(json.dumps({'source':str(source),'source_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),'overlay_sha256':hashlib.sha256(output.read_bytes()).hexdigest(),'reserved_slot_aliases':methods},indent=2)+'\n')
